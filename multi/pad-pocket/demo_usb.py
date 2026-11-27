"""Serve the mapping demo and drive a stock Pocket over local Windows USB MIDI."""
import argparse
from contextlib import ExitStack
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import importlib.util
import json
from pathlib import Path
import queue
import re
import secrets
import threading
import time


PAD_ORDER = (13, 14, 15, 16, 9, 10, 11, 12, 5, 6, 7, 8, 1, 2, 3, 4)
DEMO = Path(__file__).with_name("mapping-demo.html")
STACK_LAYOUT = DEMO.parents[2] / "deps" / "schema-rs" / "web" / "stack-layout.js"


class Pocket:
    def __init__(self, probe, bank):
        self.probe = probe
        self.bank = bank
        self.lock = threading.Lock()
        self.connection = None
        self.client = None
        self.deadline = 0

    def attach(self):
        def port(direction):
            matches = [i for i, name in self.probe.ports(direction) if name.casefold() == "smc-pad pocket"]
            if len(matches) != 1:
                raise ValueError("Connect one SMC-PAD Pocket over USB.")
            return matches[0]

        with ExitStack() as opened:
            midi = opened.enter_context(self.probe.MidiPair(port("In"), port("Out")).open())
            identity, _ = midi.request(0x11, b"", 0x11)
            if not identity.startswith(b"SMC-PAD Pocket"):
                raise ValueError("Unexpected SMC-PAD Pocket identity.")
            globals_ = midi.read(4, 0, 12)
            if globals_[10] >= 4:
                raise ValueError("The Pocket reported an unknown active preset.")
            size = self.probe.RECORD_SIZE
            address = globals_[10]*self.probe.PRESET_SIZE + (self.bank-1)*16*size
            settings = midi.settings()
            baseline = settings[address:address+16*size]
            by_note = {}
            for index, pad in enumerate(PAD_ORDER):
                record = baseline[(pad-1)*size:pad*size]
                key = (record[1] & 15, record[2])
                if record[0] != 0 or record[8] != 255 or key in by_note:
                    raise ValueError("Use a Pocket bank with unique momentary note pads.")
                by_note[key] = index
            self.midi, self.address, self.baseline = midi, address, baseline
            self.by_note, self.last, self.touched, self.globals = by_note, baseline, False, globals_
            self.next_keepalive = time.monotonic() + .3
            self.connection = opened.pop_all()

    def detach(self):
        self.client = None
        if self.connection is None:
            return
        connection, self.connection = self.connection, None
        with connection:
            if self.touched:
                self.midi.settings()
                self.midi.write_live(self.address, self.baseline)
                if self.midi.read(5, self.address, len(self.baseline)) != self.baseline:
                    raise OSError("Pocket color restoration did not match the saved colors.")
                print("Original Pocket colors restored and verified", flush=True)

    def exchange(self, client, colors):
        with self.lock:
            if self.client not in (None, client):
                raise ValueError("The Pocket is in use by another demo tab.")
            if self.connection is None:
                self.attach()
                self.client = client
            try:
                now = time.monotonic()
                if now >= self.next_keepalive:
                    if self.midi.read(4, 0, 12) != self.globals:
                        raise ValueError("Pocket settings changed. Reconnect the demo.")
                    self.next_keepalive = now + .3
                frame = self.probe.frame_payload(
                    self.baseline, [(pad-1, bytes.fromhex(rgb)) for pad,rgb in zip(PAD_ORDER, colors)]
                )
                if frame != self.last:
                    self.touched = True
                    self.midi.write_live(self.address, frame)
                    self.last = frame
                self.deadline = time.monotonic() + 5
                events = []
                while len(events) < 128:
                    try:
                        _, message = self.midi.notes.get_nowait()
                    except queue.Empty:
                        break
                    pad = self.by_note.get((message[0] & 15,message[1]))
                    if pad is not None:
                        events.append([pad, (message[0] & 240) == 144 and message[2] != 0])
                return {"events":events, "bank":self.bank}
            except (OSError, RuntimeError, TimeoutError, ValueError):
                self.detach()
                raise

    def restore_idle(self, stop):
        while not stop.wait(.5):
            with self.lock:
                if self.client is None or time.monotonic() <= self.deadline:
                    continue
                try:
                    self.detach()
                except (OSError, RuntimeError, TimeoutError, ValueError) as error:
                    print(f"Pocket disconnect: {error}", flush=True)


def serve(pocket, port):
    host = f"127.0.0.1:{port}"
    origin = f"http://{host}"
    access = secrets.token_urlsafe(24)

    class Handler(BaseHTTPRequestHandler):
        def reply(self, code, body, content_type="application/json"):
            self.send_response(code)
            self.send_header("Content-Type",content_type)
            self.send_header("Cache-Control","no-store")
            self.send_header("Content-Length",str(len(body)))
            self.end_headers()
            self.wfile.write(body)

        def do_GET(self):
            if self.headers.get("Host") != host:
                self.send_error(404)
                return
            if self.path == "/deps/schema-rs/web/stack-layout.js":
                self.reply(200, STACK_LAYOUT.read_bytes(), "application/javascript; charset=utf-8")
                return
            if self.path != "/mapping-demo.html":
                self.send_error(404)
                return
            page = DEMO.read_text(encoding="utf-8").replace("/* POCKET_ACCESS */",f"const pocketAccess = '{access}';")
            self.reply(200,page.encode(),"text/html; charset=utf-8")

        def do_POST(self):
            if (self.headers.get("Host") != host or self.headers.get("Origin") != origin
                    or self.headers.get("X-Pocket-Access") != access):
                self.send_error(403)
                return
            if self.path != "/pocket":
                self.send_error(404)
                return
            try:
                length = int(self.headers.get("Content-Length","0"))
                if not 0 < length < 1024:
                    raise ValueError("Invalid demo request length.")
                payload = json.loads(self.rfile.read(length))
                client, colors = payload["client"], payload["colors"]
                if not isinstance(client,str) or not re.fullmatch(r"[0-9a-f-]{36}",client):
                    raise ValueError("Invalid demo client.")
                if colors is None:
                    with pocket.lock:
                        if pocket.client == client:
                            pocket.detach()
                    result = {}
                else:
                    if not isinstance(colors,list) or len(colors)!=16 or not all(
                        isinstance(rgb,str) and re.fullmatch(r"[a-fA-F0-9]{6}",rgb) for rgb in colors
                    ):
                        raise ValueError("Expected sixteen RGB colors.")
                    result = pocket.exchange(client,colors)
            except (KeyError, TypeError, ValueError, OSError, RuntimeError) as error:
                self.reply(409,json.dumps({"error":str(error)}).encode())
                return
            self.reply(200,json.dumps(result).encode())

        def log_message(self, *_):
            pass

    stop = threading.Event()
    threading.Thread(target=pocket.restore_idle,args=(stop,),daemon=True).start()
    try:
        with ThreadingHTTPServer(("127.0.0.1",port),Handler) as server:
            print(f"Pocket demo at {origin}/mapping-demo.html, bank {pocket.bank}",flush=True)
            server.serve_forever()
    finally:
        stop.set()
        with pocket.lock:
            pocket.detach()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--probe", type=Path, required=True, help="Path to pocket-usb-probe.py")
    parser.add_argument("--bank", type=int, choices=range(1,8), required=True)
    parser.add_argument("--port", type=int, default=19119)
    args = parser.parse_args()
    spec = importlib.util.spec_from_file_location("pocket_probe",args.probe)
    probe = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(probe)
    serve(Pocket(probe,args.bank),args.port)


if __name__ == "__main__":
    main()
