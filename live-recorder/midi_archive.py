"""Record WinMM short messages on the take clock and export a format-1 MIDI file."""
import json
import os
from pathlib import Path
from queue import Empty, Full, Queue
import struct
from tempfile import NamedTemporaryFile
from threading import Event, Lock, Thread
import time


def message_bytes(packed):
    status = packed & 0xFF
    if status < 0x80:
        return None
    if status < 0xF0:
        length = 2 if status & 0xE0 == 0xC0 else 3
    else:
        length = {0xF1: 2, 0xF2: 3, 0xF3: 2}.get(status, 1)
    return [(packed >> (index * 8)) & 0xFF for index in range(length)]


def variable_length(value):
    encoded = [value & 0x7F]
    while value >> 7:
        value >>= 7
        encoded.append(0x80 | (value & 0x7F))
    return bytes(reversed(encoded))


def write_smf(events_path, midi_path):
    tracks = {}
    ticks = {}
    with events_path.open(encoding="utf-8") as events:
        for row in events:
            event = json.loads(row)
            message = event["bytes"]
            if message[0] >= 0xF0:
                continue
            channel = (message[0] & 0x0F) + 1
            key = event["port"], channel
            if key not in tracks:
                title = f'{event["port"]} / Ch {channel}'.encode("utf-8")
                tracks[key] = bytearray(b"\x00\xFF\x03" + variable_length(len(title)) + title)
                ticks[key] = 0
            tick = max(ticks[key], (event["offset_ns"] + 250_000) // 500_000)
            tracks[key].extend(variable_length(tick - ticks[key]))
            tracks[key].extend(message)
            ticks[key] = tick
    # Write a complete export before publishing the final name. A crash can
    # leave a temporary file, while the JSONL remains eligible for re-adoption.
    midi = NamedTemporaryFile(dir=midi_path.parent, prefix=".midi-tracks-", suffix=".tmp", delete=False)
    temporary = Path(midi.name)
    try:
        # 1000 ticks/beat at 500000 microseconds/beat yields half-millisecond ticks.
        with midi:
            midi.write(b"MThd" + struct.pack(">IHHH", 6, 1, len(tracks) + 1, 1000))
            for data in (b"\x00\xFF\x51\x03\x07\xA1\x20", *tracks.values()):
                midi.write(b"MTrk" + struct.pack(">I", len(data) + 4))
                midi.write(data)
                midi.write(b"\x00\xFF\x2F\x00")
        if os.name == "nt":
            temporary.rename(midi_path)  # Windows rename fails if the destination exists.
        else:
            midi_path.hardlink_to(temporary)
    finally:
        temporary.unlink(missing_ok=True)
    return len(tracks)


class MidiArchive:
    def __init__(self, folder, start_ns, *, resume=False):
        folder = Path(folder)
        self.start_ns = start_ns
        self.events_path = folder / "midi-events.jsonl"
        self.midi_path = folder / "midi-tracks.mid"
        if self.midi_path.exists():
            raise FileExistsError(f"MIDI recording is already finalized at {self.midi_path}")
        self._queue = Queue(maxsize=8192)
        self._lock = Lock()
        self._closed = Event()
        self._written = self._dropped = 0
        self._tracks = set()
        self._error = None
        if resume and self.events_path.exists():
            self._events = self.events_path.open("r+", encoding="utf-8", newline="")
            try:
                self._resume()
            except (OSError, ValueError):
                self._events.close()
                raise
        else:
            self._events = self.events_path.open("x", encoding="utf-8", newline="")
        self._thread = Thread(target=self._write, name="midi-archive", daemon=True)
        self._thread.start()

    def _resume(self):
        line = ""
        for line_number, line in enumerate(self._events, start=1):
            try:
                event = json.loads(line)
                port, message = event["port"], event["bytes"]
                offset, received = event["offset_ns"], event["received_ns"]
                if (not isinstance(port, str) or not isinstance(message, list) or not message or len(message) > 3
                        or type(offset) is not int or type(received) is not int
                        or offset < 0 or received - self.start_ns != offset
                        or message_bytes(int.from_bytes(bytes(message), "little")) != message):
                    raise ValueError("invalid MIDI event or take timestamp")
            except (KeyError, TypeError, ValueError, OverflowError) as error:
                raise ValueError(f"Cannot resume MIDI event log at line {line_number}") from error
            self._written += 1
            if message[0] < 0xF0:
                self._tracks.add((port, message[0] & 0x0F))
        self._events.seek(0, 2)
        if line and not line.endswith("\n"):
            self._events.write("\n")

    def capture(self, port, packed, received_ns=None):
        if received_ns is None:
            received_ns = time.perf_counter_ns()
        message = message_bytes(packed)
        if message is None or received_ns < self.start_ns:
            return
        with self._lock:
            if self._closed.is_set() or self._error:
                return
            try:
                self._queue.put_nowait((port, received_ns, message))
            except Full:
                self._dropped += 1

    def stats(self):
        with self._lock:
            return {"events": self._written, "dropped": self._dropped,
                    "tracks": len(self._tracks), "error": self._error,
                    "events_file": self.events_path.name, "file": self.midi_path.name}

    def close(self):
        with self._lock:
            self._closed.set()
        self._thread.join(timeout=8)
        if self._thread.is_alive():
            raise TimeoutError("MIDI archive is still finalizing")
        if self._error:
            raise OSError(self._error)

    def _write(self):
        try:
            with self._events:
                next_flush = time.monotonic() + 0.25
                while not self._closed.is_set() or not self._queue.empty():
                    try:
                        port, received_ns, message = self._queue.get(timeout=0.25)
                    except Empty:
                        pass
                    else:
                        self._events.write(json.dumps({"port": port, "offset_ns": received_ns - self.start_ns,
                                                       "received_ns": received_ns, "bytes": message}) + "\n")
                        with self._lock:
                            self._written += 1
                            if message[0] < 0xF0:
                                self._tracks.add((port, message[0] & 0x0F))
                    now = time.monotonic()
                    if now >= next_flush:
                        self._events.flush()
                        next_flush = now + 0.25
            write_smf(self.events_path, self.midi_path)
        except (OSError, ValueError) as error:
            with self._lock:
                self._error = str(error)
