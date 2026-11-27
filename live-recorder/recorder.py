"""Local control page for three independent capture sources."""
import argparse
import ctypes
from ctypes import wintypes
from datetime import datetime
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
import re
from pathlib import Path
import queue
import shutil
import socket
import subprocess
import sys
import threading
import time

from camera_finalize import finalize_camera
from midi_archive import MidiArchive
from midi_device_capture import discover
from remote_control import RecorderRemote

HERE = Path(__file__).resolve().parent
SOURCES = {
    "c922": ("Logitech C922", "c922.mkv"),
    "zoom": ("Zoom L6max · Master L/R", "zoom-l6-float32.wav"),
    "mpc": ("MPC · Remote Screen", "mpc-screen-live.mkv"),
}
AUXILIARY_SOURCES = {
    "midi-devices": ("MPC device MIDI", "midi-devices.jsonl"),
    "usb-dmx": ("USB-DMX · passive capture", "dmx-usb.jsonl"),
    "dmx": ("Art-Net · archive listener", "dmx-artnet.jsonl"),
}
CC = {110: "start", 111: "stop", 112: "mark"}
ACTIONS = {"start", "stop", "mark"}
ZOOM_INPUTS = ("In 1", "In 2", "In 3", "In 4", "In 5 L", "In 5 R", "In 6 L", "In 6 R",
               "In 7 L", "In 7 R", "In 8 L", "In 8 R", "Master L", "Master R")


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
        "dmx": ("dmx-progress.json",),
        "usb-dmx": ("usb-dmx-progress.json",),
        "midi-devices": ("midi-devices-progress.json",),
    }
    for filename in paths[name]:
        p = folder/filename
        try:
            if p.suffix == ".json":
                values = json.loads(p.read_text())
            else:
                tail = p.read_text(errors="replace")[-1200:]
                values = dict(line.split("=", 1) for line in tail.splitlines() if "=" in line)
            return values, time.time() - p.stat().st_mtime
        except (OSError, ValueError):
            continue
    return {}, float("inf")


class Recorder:
    def __init__(self, root, folder, grabber, *, multitrack=False, archive_midi=False,
                 dmx_listen=None, dmx_peer=None, preview_fps=0, midi_devices_config=None,
                 zoom_activity=False, zoom_disabled=()):
        self.root, self.folder, self.grabber = root, folder, grabber
        self.multitrack, self.archive_midi_enabled = multitrack, archive_midi
        self.dmx_listen, self.dmx_peer = dmx_listen, dmx_peer
        self.preview_fps = preview_fps
        self.zoom_activity = zoom_activity
        self.zoom_disabled = set(zoom_disabled)
        self.midi_devices_config = midi_devices_config
        self.configured_midi_devices = (json.loads(midi_devices_config.read_text(encoding="utf-8-sig")).get("devices", [])
                                        if midi_devices_config else [])
        self.midi_device_ids = {}
        self.midi_device_indices = set()
        self.midi_device_notice = ""
        self.midi_device_scan = threading.Lock()
        self.set_midi_devices([])
        self.adopted = folder is not None
        self.lock = threading.RLock()
        self.started = folder.stat().st_ctime if folder else None
        self.take_start_ns = None
        self.stopped = None
        self.stopping = False
        self.marks = 0
        self.processes = {}
        self.errors = {}
        self.midi_archive = None
        self.midi = "No MIDI input selected"
        self.osc = "Starting OSC"
        if self.adopted:
            self.set_take_clock()
            if self.zoom_activity and (folder/"zoom-channels.json").exists():
                self.zoom_disabled = set(json.loads((folder/"zoom-channels.json").read_text())["disabled"])
            markers = folder/"markers.jsonl"
            if markers.is_file():
                for line in markers.read_text(encoding="utf-8").splitlines():
                    try:
                        self.marks += json.loads(line).get("event") == "marker"
                    except ValueError:
                        continue
            self.start_midi_archive()
            if self.dmx_listen and not (folder/"dmx-artnet.jsonl").exists():
                self.launch_source("dmx")

    def set_take_clock(self):
        path = self.folder/"take-clock.json"
        if path.is_file():
            clock = json.loads(path.read_text(encoding="utf-8"))
            self.take_start_ns = clock["perf_start_ns"]
            self.started = clock["wall_start"]
            return
        self.take_start_ns = time.perf_counter_ns() - round(max(0, time.time()-self.started)*1e9)
        path.write_text(json.dumps({"wall_start": self.started, "perf_start_ns": self.take_start_ns,
                                    "estimated": self.adopted}), encoding="utf-8")

    def start_midi_archive(self):
        if self.archive_midi_enabled:
            try:
                resume = self.adopted and (self.folder/"midi-events.jsonl").exists()
                if resume:
                    self.midi_archive = MidiArchive(self.folder, self.take_start_ns, resume=True)
                else:
                    self.midi_archive = MidiArchive(self.folder, self.take_start_ns)
            except (ValueError, OSError) as error:
                self.errors["midi"] = str(error)

    def archive_midi_message(self, port, data):
        archive = self.midi_archive
        if archive is not None:
            archive.capture(port, data)

    def set_midi_devices(self, discovered):
        devices = {}
        for device in (*self.configured_midi_devices, *discovered):
            if device["transport"] == "usb":
                key = ("usb", device["path"], device["id"])
            else:
                key = ("alsa", device.get("U") or device.get("D"))
            index = self.midi_device_ids.setdefault(key, len(self.midi_device_ids))
            devices.setdefault(index, device)
        self.midi_devices = devices
        self.midi_device_indices.intersection_update(devices)

    def refresh_midi_devices(self):
        if not self.midi_devices_config or not self.midi_device_scan.acquire(blocking=False):
            return
        try:
            devices = discover(self.midi_devices_config)
        except (OSError, ValueError, KeyError, subprocess.SubprocessError):
            with self.lock:
                self.midi_device_notice = "Could not read MIDI devices from the MPC."
            return
        else:
            with self.lock:
                if not self.stopping and not (self.started and not self.stopped):
                    self.set_midi_devices(devices)
                    self.midi_device_notice = "" if self.midi_devices else "No supported MIDI devices found."
        finally:
            self.midi_device_scan.release()

    def select_midi_device(self, index, enabled):
        with self.lock:
            if index not in self.midi_devices:
                return 404
            if self.stopping or (self.started and not self.stopped):
                return 409
            if enabled:
                if index not in self.midi_device_indices and len(self.midi_device_indices) >= 8:
                    return 422
                self.midi_device_indices.add(index)
            else:
                self.midi_device_indices.discard(index)
            return 200

    def write_zoom_selection(self, disabled):
        part = self.folder/"zoom-channels.tmp"
        part.write_text(json.dumps({"disabled": sorted(disabled)}), encoding="utf-8")
        part.replace(self.folder/"zoom-channels.json")

    def select_zoom_channel(self, index, enabled):
        with self.lock:
            if not self.zoom_activity or not 1 <= index <= len(ZOOM_INPUTS):
                return 404
            if self.stopping:
                return 409
            disabled = self.zoom_disabled - {index} if enabled else self.zoom_disabled | {index}
            if self.started and not self.stopped:
                if not (self.folder/"zoom-channels.json").is_file():
                    return 409
                self.write_zoom_selection(disabled)
            self.zoom_disabled = disabled
            return 200

    def source_command(self, name):
        command = [sys.executable]
        if name == "zoom":
            command += [str(HERE/"zoom_asio.py"), "--folder", str(self.folder),
                        "--take-start-ns", str(self.take_start_ns)]
            if self.zoom_activity:
                command.append("--activity")
            elif self.multitrack:
                command.append("--multitrack")
        elif name == "dmx":
            command += [str(HERE/"dmx.py"), "--folder", str(self.folder), "--listen", self.dmx_listen]
            if self.dmx_peer:
                command += ["--peer", self.dmx_peer]
        elif name == "midi-devices":
            command += [str(HERE/"midi_device_capture.py"), "--folder", str(self.folder),
                        "--take-start-ns", str(self.take_start_ns),
                        "--config", str(self.midi_devices_config)]
            for index in sorted(self.midi_device_indices):
                command += ["--device-profile", json.dumps(self.midi_devices[index])]
        else:
            command += [str(HERE/"video.py"), name, str(self.folder), "--grabber", str(self.grabber),
                        "--preview-fps", str(self.preview_fps)]
        return command

    def launch_source(self, name):
        try:
            with (self.folder/f"{name}-supervisor.log").open("ab") as log:
                process = subprocess.Popen(self.source_command(name), stdout=log, stderr=log,
                                           creationflags=subprocess.CREATE_NO_WINDOW)
                self.processes[name] = process
                (self.folder/f"{name}-live.pid").write_text(str(process.pid), encoding="ascii")
        except OSError as error:
            self.errors[name] = str(error)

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
            self.adopted = False
            self.errors, self.processes = {}, {}
            self.midi_archive = None
            self.set_take_clock()
            self.start_midi_archive()
            if self.zoom_activity:
                self.write_zoom_selection(self.zoom_disabled)
            for name in SOURCES:
                self.launch_source(name)
            if self.dmx_listen:
                self.launch_source("dmx")
            if self.midi_device_indices:
                self.launch_source("midi-devices")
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
            if self.midi_archive is not None:
                try:
                    self.midi_archive.close()
                except (OSError, ValueError) as error:
                    self.errors["midi"] = str(error)
            for process in list(self.processes.values()):
                try:
                    process.wait(12)
                except subprocess.TimeoutExpired:
                    process.terminate()
            if self.adopted:
                if not (self.folder/"c922-live.pid").exists():
                    self.stop_adopted_camera()
                ready_by = time.monotonic() + 8
                for name in (*SOURCES, *AUXILIARY_SOURCES):
                    if name in self.processes:
                        continue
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
        if pid is None:
            return
        try:
            if alive(pid):
                script = HERE/"stop_adopted_camera.ps1"
                subprocess.run(["powershell.exe", "-NoProfile", "-File", str(script), "-CapturePid", str(pid),
                                "-Folder", str(self.folder)], capture_output=True, text=True, timeout=35, check=True)
            finalize_camera(self.folder)
        except (OSError, ValueError, subprocess.SubprocessError) as error:
            detail = getattr(error, "stderr", "") or str(error)
            self.errors["c922"] = detail.strip()

    def status(self):
        with self.lock:
            rows = []
            sources = dict(SOURCES)
            if self.folder and (self.folder/"usb-dmx-live.pid").exists():
                sources["usb-dmx"] = AUXILIARY_SOURCES["usb-dmx"]
            if self.dmx_listen or (self.folder and (self.folder/"dmx-artnet.jsonl").exists()):
                sources["dmx"] = AUXILIARY_SOURCES["dmx"]
            if self.midi_device_indices or (self.folder and (self.folder/"midi-devices.jsonl").exists()):
                sources["midi-devices"] = AUXILIARY_SOURCES["midi-devices"]
            for name, (label, filename) in sources.items():
                if self.folder:
                    progress, age = recent_progress(self.folder, name)
                    process = self.processes.get(name)
                    running = process.poll() is None if process else alive(pid_from(self.folder, name))
                    if name == "c922" and not (self.folder/filename).exists() and (self.folder/"c922-finalized.mkv").is_file():
                        filename = "c922-finalized.mkv"
                    if name == "mpc" and (self.folder/"mpc-timed-progress.txt").exists():
                        filename = "mpc-screen-timed.mkv"
                    if name == "zoom" and progress.get("file") == "zoom-l6-multitrack-float32.wav":
                        filename = progress["file"]
                        label = "Zoom L6max · multitrack"
                    if name == "zoom" and progress.get("mode") == "activity":
                        filename = "zoom-progress.json"
                        label = "Zoom L6max · signal-triggered"
                    path = self.folder/filename
                    if self.errors.get(name):
                        state = "Error"
                    elif self.stopping:
                        state = "Saving"
                    elif running:
                        if name == "midi-devices":
                            if any(device["connected"] for device in progress.get("devices", [])):
                                state = "Recording" if progress.get("events") else "Listening"
                            else:
                                state = "Waiting for devices"
                        elif name in AUXILIARY_SOURCES:
                            last = progress.get("last_frame")
                            state = "Recording" if last and time.time() - last < 4 else "Waiting for frames"
                        elif name == "zoom" and age < 4 and progress.get("mode") == "activity":
                            state = "Recording" if any(t["state"] == "recording" for t in progress["tracks"]) else "Listening"
                        else:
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
                    size = int(progress.get("total_size") or progress.get("bytes") or 0)
                    try:
                        file_size = path.stat().st_size
                    except FileNotFoundError:
                        pass
                    else:
                        size = file_size if filename == "c922-finalized.mkv" else max(size, file_size)
                else:
                    progress, size, state = {}, 0, "Ready"
                rows.append({"id": name, "label": label, "file": filename, "state": state, "bytes": size,
                            "progress": progress, "error": self.errors.get(name, "")})
            if self.archive_midi_enabled:
                stats = self.midi_archive.stats() if self.midi_archive else {}
                error = self.errors.get("midi") or stats.get("error") or ""
                if error:
                    state = "Error"
                elif self.stopped:
                    state = "Saved"
                elif self.stopping:
                    state = "Saving"
                elif self.midi_archive:
                    state = "Recording" if stats.get("events") else "Listening"
                else:
                    state = "Ready"
                events = self.folder/"midi-events.jsonl" if self.folder else None
                rows.append({"id": "midi", "label": "MIDI archive", "file": "midi-tracks.mid", "state": state,
                             "bytes": events.stat().st_size if events and events.exists() else 0,
                             "progress": stats, "error": error})
            at = self.stopped or time.time()
            available = self.root if self.root.exists() else self.root.anchor
            return {"recording": bool(self.started and not self.stopped), "saving": self.stopping,
                    "seconds": max(0, at-self.started) if self.started else 0, "marks": self.marks,
                    "folder": str(self.folder or self.root), "free": shutil.disk_usage(available).free,
                    "sources": rows, "midi": self.midi, "osc": self.osc,
                    "midi_discovery": bool(self.midi_devices_config), "midi_device_notice": self.midi_device_notice,
                    "midi_devices": [{"id": index, "name": device["name"], "enabled": index in self.midi_device_indices,
                                      "two_way": device["transport"] == "usb" or all(key in device for key in ("U", "D")),
                                      "send_only": device["transport"] == "alsa" and "U" not in device}
                                     for index, device in self.midi_devices.items()],
                    "zoom_inputs": [{"index": index, "name": name, "enabled": index not in self.zoom_disabled}
                                    for index, name in enumerate(ZOOM_INPUTS, 1)] if self.zoom_activity else [],
                    "next_audio": ("Signal-triggered Zoom inputs" if self.zoom_activity else
                                   "All native Zoom inputs" if self.multitrack else "Zoom Master L/R")}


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
        if event != 0x3C3:
            return
        recorder.archive_midi_message(ports[port], data)
        if data & 0xF0 != 0xB0:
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
            elif self.path == "/api/midi-devices/refresh":
                recorder.refresh_midi_devices()
                self.reply({"accepted": True})
            elif re.fullmatch(r"/api/zoom-channel/[0-9]{1,2}/(on|off)", self.path):
                _, _, _, index, enabled = self.path.split("/")
                try:
                    status = recorder.select_zoom_channel(int(index), enabled == "on")
                except OSError:
                    status = 503
                messages = {404: "Unknown Zoom input", 409: "Channel selection is unavailable for this take",
                            503: "Could not save the channel selection. Try again."}
                self.reply({"error": messages[status]} if status != 200 else {"accepted": True}, status=status)
            elif (device := re.fullmatch(r"midi-device/([0-9]{1,8})/(on|off)", action)) and self.path.startswith("/api/"):
                status = recorder.select_midi_device(int(device[1]), device[2] == "on")
                messages = {404: "Unknown MIDI device", 409: "Select devices between takes",
                            422: "Choose up to eight MIDI devices"}
                self.reply({"error": messages[status]} if status != 200 else {"accepted": True}, status=status)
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

    if recorder.midi_devices_config:
        threading.Thread(target=recorder.refresh_midi_devices, daemon=True).start()
    if settings.remote_token_file:
        token = bytes.fromhex(settings.remote_token_file.read_text(encoding="ascii").strip())
        remote = RecorderRemote(recorder, commands, token, {"127.0.0.1", *settings.remote_peer})
        threading.Thread(target=remote.serve, args=(settings.remote_bind, settings.remote_port), daemon=True).start()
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
    zoom = parser.add_mutually_exclusive_group()
    zoom.add_argument("--multitrack", action="store_true", help="Record all native Zoom inputs on new takes")
    zoom.add_argument("--zoom-activity", action="store_true", help="Record Zoom inputs only after signal")
    parser.add_argument("--zoom-disabled", default="", help="Comma-separated Zoom input indices to disable initially")
    parser.add_argument("--archive-midi", action="store_true", help="Record all short messages from the selected input")
    parser.add_argument("--midi-devices-config", type=Path, help="Record selected Key 37 MIDI devices")
    parser.add_argument("--dmx-listen", help="Optional archival Art-Net listener, e.g. 127.0.0.1:19110")
    parser.add_argument("--dmx-peer", help="Accept archive packets from this IPv4 address only")
    parser.add_argument("--preview-fps", type=int, choices=(0, 1, 2, 4), default=0)
    parser.add_argument("--remote-token-file", type=Path)
    parser.add_argument("--remote-bind", default="127.0.0.1")
    parser.add_argument("--remote-port", type=int, default=19111)
    parser.add_argument("--remote-peer", action="append", default=[])
    settings = parser.parse_args()
    try:
        zoom_disabled = {int(index) for index in settings.zoom_disabled.split(",")} if settings.zoom_disabled else set()
        if any(not 1 <= index <= len(ZOOM_INPUTS) for index in zoom_disabled):
            raise ValueError
    except ValueError:
        parser.error("--zoom-disabled must contain Zoom input indices 1–14")
    serve(Recorder(settings.root, settings.adopt, settings.grabber, multitrack=settings.multitrack,
                   archive_midi=settings.archive_midi, dmx_listen=settings.dmx_listen,
                   dmx_peer=settings.dmx_peer, preview_fps=settings.preview_fps,
                   midi_devices_config=settings.midi_devices_config, zoom_activity=settings.zoom_activity,
                   zoom_disabled=zoom_disabled), settings.port)
