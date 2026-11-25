"""Capture the Key 37 PCM pilot to stereo float RF64 and optionally feed a desktop SchÃƒÆ’Ã‚Â©ma block."""
import argparse
from collections import deque
from dataclasses import dataclass
import ipaddress
import json
import math
from pathlib import Path
import queue
import socket
import struct
import threading
import time
from urllib.parse import urlsplit
import urllib.request

BLOCK = 128
HEADER = struct.Struct("<4sIQIHBB")
SAMPLES = struct.Struct(f"<{BLOCK * 2}f")
ZERO = (0.0,) * (BLOCK * 2)
SILENCE_TIMEOUT = 0.4


@dataclass(frozen=True)
class Packet:
    epoch: int
    frame: int
    rate: int
    samples: tuple

    def encode(self):
        return HEADER.pack(b"SCP1", self.epoch, self.frame, self.rate, BLOCK, 2, 0) + SAMPLES.pack(*self.samples)


def decode(data):
    if len(data) != HEADER.size + SAMPLES.size:
        raise ValueError("Unexpected packet size")
    magic, epoch, frame, rate, block, channels, flags = HEADER.unpack_from(data)
    if (magic, block, channels, flags) != (b"SCP1", BLOCK, 2, 0) or not epoch or frame % BLOCK or not 8000 <= rate <= 192000:
        raise ValueError("Unsupported PCM packet header")
    samples = SAMPLES.unpack_from(data, HEADER.size)
    if not all(math.isfinite(sample) and abs(sample) <= 1e6 for sample in samples):
        raise ValueError("Invalid PCM sample")
    return Packet(epoch, frame, rate, samples)


class Reorder:
    def __init__(self, wait_blocks=4):
        if not 1 <= wait_blocks <= 32:
            raise ValueError("Jitter buffer must hold 1 to 32 blocks")
        self.wait_blocks = wait_blocks
        self.epoch = None
        self.old_epochs = deque(maxlen=16)
        self.rate = 0
        self.frame = 0
        self.pending = {}
        self.missing = 0
        self.restarts = 0
        self.discontinuities = 0

    def feed(self, packet):
        if packet.epoch in self.old_epochs:
            return []
        if packet.epoch != self.epoch:
            if self.epoch is not None:
                self.old_epochs.append(self.epoch)
                self.restarts += 1
            self.epoch, self.rate, self.frame = packet.epoch, packet.rate, packet.frame
            self.pending.clear()
        if packet.rate != self.rate or packet.frame < self.frame:
            return []
        # A suspend or an unbounded frame jump starts a new clock segment.
        if packet.frame - self.frame > self.rate:
            self.pending.clear()
            self.frame = packet.frame
            self.discontinuities += 1
        self.pending.setdefault(packet.frame, packet)
        if self.frame not in self.pending and len(self.pending) < self.wait_blocks:
            return []
        out = []
        if self.frame not in self.pending:
            out = self.silence_until(min(self.pending))
        while self.frame in self.pending:
            out.append(self.pending.pop(self.frame))
            self.frame += BLOCK
        return out

    def silence_until(self, end):
        out = []
        while self.frame < end:
            out.append(Packet(self.epoch, self.frame, self.rate, ZERO))
            self.missing += 1
            self.frame += BLOCK
        return out

    def flush(self):
        if not self.pending:
            return []
        out = []
        last = max(self.pending)
        while self.frame <= last:
            packet = self.pending.pop(self.frame, None)
            if packet is None:
                out.extend(self.silence_until(self.frame + BLOCK))
            else:
                out.append(packet)
                self.frame += BLOCK
        return out


class Recorder:
    def __init__(self, directory):
        import soundfile
        self.soundfile = soundfile
        self.directory = directory
        self.file = None
        self.expected = None
        self.segments = []

    def write(self, packet):
        key = (packet.epoch, packet.frame, packet.rate)
        if self.expected != key:
            self.close()
            path = self.directory / f"pcm-{packet.epoch:08x}-{packet.frame:016x}.wav"
            self.segments.append({"file": path.name, "epoch": packet.epoch, "first_frame": packet.frame,
                                  "sample_rate": packet.rate, "desktop_wall_ns": time.time_ns()})
            self.file = self.soundfile.SoundFile(path, mode="x", samplerate=packet.rate,
                                                 channels=2, format="RF64", subtype="FLOAT")
        # Raw float PCM bypasses normalization and retains independent L/R even above unity.
        self.file.buffer_write(SAMPLES.pack(*packet.samples), dtype="float32")
        self.expected = (packet.epoch, packet.frame + BLOCK, packet.rate)

    def close(self):
        if self.file:
            self.file.close()
        self.file, self.expected = None, None


class DesktopInput:
    def __init__(self, address, slot):
        url = urlsplit(address)
        if (url.scheme, url.hostname) != ("http", "127.0.0.1") or url.path not in {"", "/"}:
            raise ValueError("The desktop adapter targets a standalone local SchÃƒÆ’Ã‚Â©ma engine")
        self.url = address.rstrip("/") + "/api/inputs"
        self.slot = slot
        self.pending = queue.Queue(maxsize=1)
        self.worker = threading.Thread(target=self.run, daemon=True)
        self.worker.start()

    def offer(self, packet):
        try:
            self.pending.get_nowait()
        except queue.Empty:
            pass
        self.pending.put_nowait(packet)

    def run(self):
        next_send = 0.0
        failed = False
        while True:
            packet = self.pending.get()
            if time.monotonic() < next_send:
                time.sleep(max(0, next_send - time.monotonic()))
                try:
                    packet = self.pending.get_nowait()
                except queue.Empty:
                    pass
            next_send = time.monotonic() + 1 / 30
            # Studio runs an analysis frame clock. It takes one channel per input slot.
            body = {"type": "audio", "slot": self.slot,
                    "audio": {"samples": packet.samples[::2], "sample_rate": packet.rate}}
            request = urllib.request.Request(self.url, data=json.dumps(body).encode("utf-8"),
                                             headers={"Content-Type": "application/json"})
            try:
                with urllib.request.urlopen(request, timeout=0.3):
                    pass
                if failed:
                    print("Desktop PCM input resumed", flush=True)
                failed = False
            except OSError as error:
                if not failed:
                    print(f"Desktop PCM input unavailable: {error}", flush=True)
                failed = True


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path)
    parser.add_argument("--bind", default="127.0.0.1")
    parser.add_argument("--peer", default="127.0.0.1")
    parser.add_argument("--port", default=19112, type=int)
    parser.add_argument("--jitter-blocks", default=4, type=int)
    parser.add_argument("--desktop-url")
    parser.add_argument("--desktop-slot", default=0, type=int)
    parser.add_argument("--stop-file", type=Path)
    args = parser.parse_args()
    if not 0 <= args.desktop_slot <= 31 or not 1 <= args.port <= 65535:
        parser.error("Desktop slot must be 0â€“255 and UDP port must be 1â€“65535")
    args.directory.mkdir(parents=True, exist_ok=False)
    peer = str(ipaddress.IPv4Address(args.peer))
    recorder = Recorder(args.directory)
    reorder = Reorder(args.jitter_blocks)
    desktop = DesktopInput(args.desktop_url, args.desktop_slot) if args.desktop_url else None
    last = None
    last_arrival = time.monotonic()
    gaps_flushed = False
    rejected = 0
    blocks = 0
    try:
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as listener:
            listener.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 1024 * 1024)
            listener.bind((args.bind, args.port))
            listener.settimeout(0.015)
            print(f"Listening on {args.bind}:{args.port}, receiving only from {peer}", flush=True)
            next_stop_check = 0.0
            while True:
                now = time.monotonic()
                if args.stop_file and now >= next_stop_check:
                    if args.stop_file.exists():
                        break
                    next_stop_check = now + 0.1
                try:
                    raw, sender = listener.recvfrom(2048)
                except socket.timeout:
                    for ordered in reorder.flush():
                        recorder.write(ordered)
                        blocks += 1
                    if desktop and last and not gaps_flushed and time.monotonic() - last_arrival >= SILENCE_TIMEOUT:
                        desktop.offer(Packet(last.epoch, last.frame, last.rate, ZERO))
                        gaps_flushed = True
                    continue
                if sender[0] != peer:
                    continue
                try:
                    packet = decode(raw)
                except ValueError:
                    rejected += 1
                    continue
                for ordered in reorder.feed(packet):
                    recorder.write(ordered)
                    blocks += 1
                    last = ordered
                    if desktop:
                        desktop.offer(ordered)
                    last_arrival = time.monotonic()
                    gaps_flushed = False
    except KeyboardInterrupt:
        pass
    finally:
        for ordered in reorder.flush():
            recorder.write(ordered)
            blocks += 1
        recorder.close()
        report = {"written_blocks": blocks, "silenced_blocks": reorder.missing, "restarts": reorder.restarts,
                  "discontinuities": reorder.discontinuities, "rejected_packets": rejected,
                  "segments": recorder.segments}
        (args.directory / "transport.json").write_text(json.dumps(report, indent=2), encoding="utf-8")


if __name__ == "__main__":
    main()
