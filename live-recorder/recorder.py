"""Local control page for three independent capture sources."""
import argparse
import ctypes
from ctypes import wintypes
from datetime import datetime
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
from pathlib import Path
import queue
import shutil
import socket
import subprocess
import sys
import threading
import time

HERE = Path(__file__).resolve().parent
SOURCES = {
    "c922": ("Logitech C922", "c922.mkv"),
    "zoom": ("Zoom L6max · Master L/R", "zoom-l6-float32.wav"),
    "mpc": ("MPC · Remote Screen", "mpc-screen-live.mkv"),
}
CC = {110: "start", 111: "stop", 112: "mark"}
ACTIONS = {"start", "stop", "mark"}


def pid_from(folder, name):
    handles = [folder/f"{name}-live.pid", folder/f"{name}.pid"] if name != "mpc" else [folder/"mpc-live.pid"]
    for handle in handles:
        try:
            return int(handle.read_text(encoding="utf-8-sig"))
        except (OSError, ValueError):
            pass
    return None


def alive(pid):
    if pid is None:
        return False
    kernel = ctypes.windll.kernel32
    handle = kernel.OpenProcess(0x100000, False, pid)  # SYNCHRONIZE
    if not handle:
        return False
    try:
        return kernel.WaitForSingleObject(handle, 0) == 258
    finally:
        kernel.CloseHandle(handle)


def recent_progress(folder, name):
    paths = {
        "c922": ("c922-live-progress.txt", "c922-progress.txt"),
        "mpc": ("mpc-timed-progress.txt", "mpc-live-progress.txt"),
        "zoom": ("zoom-progress.json",),
    }
    for filename in paths[name]:
        p = folder/filename
        try:
            if name == "zoom":
                values = json.loads(p.read_text())
            else:
                tail = p.read_text(errors="replace")[-1200:]
                values = dict(line.split("=", 1) for line in tail.splitlines() if "=" in line)
            return values, time.time() - p.stat().st_mtime
        except (OSError, ValueError):
            continue
    return {}, float("inf")


class Recorder:
    def __init__(self, root, folder, grabber):
        self.root, self.folder, self.grabber = root, folder, grabber
        self.lock = threading.RLock()
        self.started = folder.stat().st_ctime if folder else None
        self.stopped = None
        self.stopping = False
        self.marks = 0
        self.processes = {}
        self.errors = {}
        self.midi = "No MIDI input selected"
        self.osc = "Starting OSC"

    def start(self):
        with self.lock:
            if self.stopping or (self.started and not self.stopped):
                return
            self.root.mkdir(parents=True, exist_ok=True)
            if shutil.disk_usage(self.root).free < 2 * 2**30:
                raise RuntimeError("Less than 2 GiB free on the capture drive")
            datetime_now = datetime.now().astimezone()
            self.folder = self.root/datetime_now.strftime("%Y-%m-%d_%H-%M-%S-%f")
            self.folder.mkdir()
            self.started, self.stopped, self.marks = time.time(), None, 0
            self.errors, self.processes = {}, {}
            for name in SOURCES:
                command = [sys.executable]
                if name == "zoom":
                    command += [str(HERE/"zoom_asio.py"), "--folder", str(self.folder)]
                else:
                    command += [str(HERE/"video.py"), name, str(self.folder), "--grabber", str(self.grabber)]
                try:
                    with (self.folder/f"{name}-supervisor.log").open("ab") as log:
                        process = subprocess.Popen(command, stdout=log, stderr=log,
                                                   creationflags=subprocess.CREATE_NO_WINDOW)
                        self.processes[name] = process
                        (self.folder/f"{name}-live.pid").write_text(str(process.pid), encoding="ascii")
                except OSError as error:
                    self.errors[name] = str(error)
            self.event("start")

    def event(self, name):
        stamp = datetime.now().astimezone().isoformat(timespec="milliseconds")
        with (self.folder/"markers.jsonl").open("a", encoding="utf-8") as file:
            file.write(json.dumps({"event": name, "time": stamp, "offset": round(time.time()-self.started, 3)})+"\n")

    def mark(self):
        with self.lock:
            if self.started and not self.stopped and not self.stopping:
                self.event("marker")
                self.marks += 1

    def stop(self):
        with self.lock:
            if not self.started or self.stopped or self.stopping:
                return
            self.stopping = True
            self.event("stop")
            (self.folder/"stop-take").touch()
        try:
            for process in list(self.processes.values()):
                try:
                    process.wait(12)
                except subprocess.TimeoutExpired:
                    process.terminate()
            if not self.processes:
                if not (self.folder/"c922-live.pid").exists():
                    self.stop_adopted_camera()
                ready_by = time.monotonic() + 8
                for name in SOURCES:
                    pid = pid_from(self.folder, name)
                    while alive(pid) and time.monotonic() < ready_by:
                        time.sleep(0.2)
                    if alive(pid):
                        self.errors[name] = "Recorder did not finalize within eight seconds"
        finally:
            with self.lock:
                self.stopped, self.stopping = time.time(), False

    def stop_adopted_camera(self):
        pid = pid_from(self.folder, "c922")
        if not alive(pid):
            return
        script = HERE/"stop_adopted_camera.ps1"
        result = subprocess.run(["powershell.exe", "-NoProfile", "-File", str(script), "-CapturePid", str(pid),
                                 "-Folder", str(self.folder)], capture_output=True, text=True, timeout=35)
        if result.returncode:
            self.errors["c922"] = result.stderr.strip() or "Existing camera recording needs manual stop"

    def status(self):
        with self.lock:
            rows = []
            for name, (label, filename) in SOURCES.items():
                if self.folder:
                    progress, age = recent_progress(self.folder, name)
                    process = self.processes.get(name)
                    running = process.poll() is None if process else alive(pid_from(self.folder, name))
                    if name == "mpc" and (self.folder/"mpc-timed-progress.txt").exists():
                        filename = "mpc-screen-timed.mkv"
                    path = self.folder/filename
                    if self.errors.get(name):
                        state = "Error"
                    elif self.stopping:
                        state = "Saving"
                    elif running:
                        state = "Recording" if age < 4 else "Waiting for data"
                    elif path.exists() and self.stopped:
                        state = "Saved"
                    else:
                        state = "Stopped" if self.stopped else "Source unavailable"
                        logs = list(self.folder.glob(f"{name}*supervisor.log"))
                        if logs:
                            details = logs[0].read_text(errors="replace").splitlines()
                            if details:
                                self.errors[name] = details[-1][:200]
                    size = int(progress.get("total_size", 0) or 0)
                    if path.exists():
                        size = max(size, path.stat().st_size)
                else:
                    progress, size, state = {}, 0, "Ready"
                rows.append({"id": name, "label": label, "file": filename, "state": state, "bytes": size,
                            "progress": progress, "error": self.errors.get(name, "")})
            at = self.stopped or time.time()
            available = self.root if self.root.exists() else self.root.anchor
            return {"recording": bool(self.started and not self.stopped), "saving": self.stopping,
                    "seconds": max(0, at-self.started) if self.started else 0, "marks": self.marks,
                    "folder": str(self.folder or self.root), "free": shutil.disk_usage(available).free,
                    "sources": rows, "midi": self.midi, "osc": self.osc}


class MidiCaps(ctypes.Structure):
    _fields_ = [("manufacturer", wintypes.WORD), ("product", wintypes.WORD),
                ("version", wintypes.UINT), ("name", wintypes.WCHAR*32), ("support", wintypes.DWORD)]


def midi_loop(recorder, commands, port):
    winmm = ctypes.windll.winmm
    ports = {}
    for index in range(winmm.midiInGetNumDevs()):
        caps = MidiCaps()
        if not winmm.midiInGetDevCapsW(index, ctypes.byref(caps), ctypes.sizeof(caps)):
            ports[index] = caps.name
    choices = [i for i, name in ports.items() if (name == port if port else "MPC" in name.upper())]
    if len(choices) != 1:
        recorder.midi = "Available: " + ", ".join(ports.values()) if ports else "No Windows MIDI inputs"
        return
    handle = wintypes.HANDLE()
    callback_type = ctypes.WINFUNCTYPE(None, wintypes.HANDLE, wintypes.UINT, ctypes.c_size_t,
                                      ctypes.c_size_t, ctypes.c_size_t)
    held = set()

    @callback_type
    def receive(_handle, event, _user, data, _time):
        if event != 0x3C3 or data & 0xF0 != 0xB0:
            return
        control = (data >> 8) & 0x7F
        if control in CC:
            if ((data >> 16) & 0x7F) < 64:
                held.discard(control)
            elif control not in held:
                held.add(control)
                try:
                    commands.put_nowait(CC[control])
                except queue.Full:
                    pass

    port = choices[0]
    result = winmm.midiInOpen(ctypes.byref(handle), port, ctypes.cast(receive, ctypes.c_void_p), 0, 0x30000)
    if result:
        recorder.midi = f"{ports[port]} unavailable (WinMM {result})"
        return
    if winmm.midiInStart(handle):
        winmm.midiInClose(handle)
        recorder.midi = f"Cannot start {ports[port]}"
        return
    recorder.midi = f"{ports[port]} · CC 110 / 111 / 112"
    threading.Event().wait()


def osc_loop(recorder, commands, host, port, peers):
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as server:
        try:
            server.bind((host, port))
        except OSError as error:
            recorder.osc = str(error)
            return
        recorder.osc = f"{host}:{port} · /record/start · /record/stop · /record/mark"
        patterns = {}
        for action in ACTIONS:
            path = f"/record/{action}".encode()+b"\0"
            patterns[path+bytes(-len(path) % 4)+b",\0\0\0"] = action
        while True:
            message, who = server.recvfrom(256)
            if who[0] in peers and message in patterns:
                try:
                    commands.put_nowait(patterns[message])
                except queue.Full:
                    pass


def serve(recorder, port):
    origin = f"http://127.0.0.1:{port}"

    class Handler(BaseHTTPRequestHandler):
        def reply(self, value, mime="application/json", status=200):
            body = json.dumps(value).encode() if mime == "application/json" else value
            self.send_response(status)
            self.send_header("Content-Type", mime)
            self.send_header("Content-Length", str(len(body)))
            self.send_header("Cache-Control", "no-store")
            self.end_headers()
            self.wfile.write(body)

        def do_GET(self):
            if self.path == "/":
                self.reply((HERE/"index.html").read_bytes(), "text/html; charset=utf-8")
            elif self.path == "/api/status":
                self.reply(recorder.status())
            else:
                self.reply({"error": "Not found"}, status=404)

        def do_POST(self):
            action = self.path.removeprefix("/api/")
            if self.headers.get("Origin") != origin or self.headers.get("Host") != f"127.0.0.1:{port}":
                self.reply({"error": "Open and control the recorder from its local page"}, status=403)
            elif action not in ACTIONS or self.path != f"/api/{action}":
                self.reply({"error": "Unknown command"}, status=404)
            else:
                try:
                    commands.put_nowait(action)
                    self.reply({"accepted": True}, status=202)
                except queue.Full:
                    self.reply({"error": "Recorder is busy"}, status=503)

        def log_message(self, *_args):
            pass

    commands = queue.Queue(maxsize=16)

    def dispatch():
        while True:
            action = commands.get()
            try:
                getattr(recorder, action)()
            except (OSError, RuntimeError, subprocess.SubprocessError) as error:
                recorder.errors["c922"] = str(error)

    for target, target_args in (
        (dispatch, ()),
        (midi_loop, (recorder, commands, settings.midi)),
        (osc_loop, (recorder, commands, settings.osc_bind, settings.osc_port, {"127.0.0.1", *settings.osc_peer})),
    ):
        threading.Thread(target=target, args=target_args, daemon=True).start()
    ThreadingHTTPServer(("127.0.0.1", port), Handler).serve_forever()


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", type=Path, default=Path(r"E:\Schéma Live Sessions"))
    parser.add_argument("--adopt", type=Path)
    parser.add_argument("--grabber", type=Path, default=HERE/"mpc-capture.exe")
    parser.add_argument("--port", type=int, default=19108)
    parser.add_argument("--osc-bind", default="127.0.0.1")
    parser.add_argument("--osc-port", type=int, default=19109)
    parser.add_argument("--osc-peer", action="append", default=[])
    parser.add_argument("--midi")
    settings = parser.parse_args()
    serve(Recorder(settings.root, settings.adopt, settings.grabber), settings.port)
