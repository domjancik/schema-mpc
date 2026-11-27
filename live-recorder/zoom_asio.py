"""Record native float32 from the Zoom ASIO driver on Windows."""
import argparse
import ctypes as c
import json
import pathlib
import queue
import sys
import time
import uuid
import winreg

import numpy as np
import soundfile as sf
from zoom_activity import ActivityTracks

L, D, P = c.c_long, c.c_double, c.c_void_p
CALL = c.WINFUNCTYPE
BufferSwitch = CALL(None, L, L)
RateChanged = CALL(None, D)
Message = CALL(L, L, L, P, P)
TimeSwitch = CALL(P, P, L, L)


class Buffer(c.Structure):
    _fields_ = [("input", L), ("channel", L), ("address", P * 2)]


class Channel(c.Structure):
    _fields_ = [("index", L), ("input", L), ("active", L), ("group", L), ("sample_type", L), ("name", c.c_char * 32)]


class Callbacks(c.Structure):
    _fields_ = [("switch", BufferSwitch), ("rate", RateChanged), ("message", Message), ("timed", TimeSwitch)]



def selected_channels(channels, requested, multitrack):
    if multitrack:
        selected = list(range(1, len(channels) + 1))
    elif requested:
        selected = [int(index) for index in requested.split(",")]
    else:
        if len(channels) < 2:
            raise ValueError("Zoom stereo mode needs a master pair")
        selected = [len(channels) - 1, len(channels)]
    if not selected or any(index < 1 or index > len(channels) for index in selected):
        raise ValueError("Selected Zoom channel index is outside the driver's inputs")
    if len(set(selected)) != len(selected):
        raise ValueError("Each Zoom channel must be selected once")
    if any(channels[index - 1]["sample_type"] != 19 for index in selected):
        raise ValueError("Selected Zoom inputs must provide native ASIO Float32LSB (type 19)")
    return selected


class AudioTimeline:
    def __init__(self, file, buffer_frames, channels):
        self.file = file
        self.buffer_frames = buffer_frames
        self.channels = channels
        self.next_buffer = 0
        self.first_sample_ns = None
        self.gap_frames = 0
        self.peaks = np.zeros(channels, dtype=np.float32)

    @property
    def frames(self):
        return self.next_buffer * self.buffer_frames

    def finish(self, end_buffer):
        missing = end_buffer - self.next_buffer
        if missing <= 0:
            return
        gap = missing * self.buffer_frames
        zero = np.zeros((min(gap, 16384), self.channels), dtype=np.float32)
        for index in range(0, gap, len(zero)):
            self.file.write(zero[:gap-index])
        self.gap_frames += gap
        self.next_buffer = end_buffer

    def write(self, blocks):
        def write_batch(batch):
            if batch:
                data = np.concatenate(batch)
                self.file.write(data)
                peak = np.max(np.abs(data), axis=0)
                np.maximum(self.peaks, np.where(np.isfinite(peak), peak, 0), out=self.peaks)
                batch.clear()

        batch = []
        for sequence, first_sample_ns, block in blocks:
            if self.first_sample_ns is None:
                self.first_sample_ns = first_sample_ns
            if sequence != self.next_buffer:
                write_batch(batch)
                self.finish(sequence)
            batch.append(np.column_stack([np.frombuffer(raw, dtype="<f4") for raw in block]))
            self.next_buffer += 1
        write_batch(batch)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--probe", action="store_true")
    parser.add_argument("--folder", type=pathlib.Path)
    parser.add_argument("--driver", default="ZOOM L6max ASIO Driver")
    routing = parser.add_mutually_exclusive_group()
    routing.add_argument("--channels", default="", help="Comma-separated native input indices")
    routing.add_argument("--multitrack", action="store_true", help="Record all native inputs in one RF64 WAV")
    routing.add_argument("--activity", action="store_true", help="Write each active input to its own RF64 WAV")
    parser.add_argument("--trigger-dbfs", type=float, default=-55)
    parser.add_argument("--take-start-ns", type=int, help="Shared Windows perf-counter timestamp at take start")
    args = parser.parse_args()
    if not args.probe and args.folder is None:
        parser.error("--folder is required when recording")
    if not -120 <= args.trigger_dbfs <= 0:
        parser.error("--trigger-dbfs must be between -120 and 0")

    with winreg.OpenKey(winreg.HKEY_LOCAL_MACHINE, rf"SOFTWARE\ASIO\{args.driver}") as key:
        driver_id = uuid.UUID(winreg.QueryValueEx(key, "CLSID")[0]).bytes_le
    guid = (c.c_ubyte * 16).from_buffer_copy(driver_id)
    asio = P()
    ole = c.windll.ole32
    ole.CoInitialize(None)
    try:
        result = ole.CoCreateInstance(c.byref(guid), None, 1, c.byref(guid), c.byref(asio))
        if result != 0 or not asio:
            raise RuntimeError(f"Cannot create {args.driver} ({result:#x})")
        table = c.cast(asio, c.POINTER(c.POINTER(P))).contents

        def call(index, result_type, types=(), *values):
            return CALL(result_type, P, *types)(table[index])(asio, *values)

        def check(index, types=(), *values):
            result = call(index, L, types, *values)
            if result != 0:
                raise RuntimeError(f"Zoom ASIO operation {index} returned {result}")

        desktop = c.windll.user32.GetDesktopWindow
        desktop.restype = P
        if not call(3, L, (P,), desktop()):
            error = c.create_string_buffer(124)
            call(6, None, (P,), error)
            raise RuntimeError(f"Cannot initialize {args.driver}: {error.value.decode(errors='replace')}")
        inputs, outputs, rate = L(), L(), D()
        check(9, (P, P), c.byref(inputs), c.byref(outputs))
        check(13, (P,), c.byref(rate))
        channels = []
        for index in range(inputs.value):
            channel = Channel(index=index, input=1)
            check(18, (P,), c.byref(channel))
            channels.append({"index": index + 1, "name": channel.name.decode(errors="replace"),
                             "sample_type": channel.sample_type})
        print(json.dumps({"driver": args.driver, "sample_rate": rate.value, "channels": channels}), flush=True)
        if args.probe:
            return
        selected = selected_channels(channels, args.channels, args.multitrack or args.activity)
        channel_names = [channels[index - 1]["name"] for index in selected]
        minimum, maximum, preferred, step = L(), L(), L(), L()
        check(11, (P, P, P, P), c.byref(minimum), c.byref(maximum), c.byref(preferred), c.byref(step))
        count = preferred.value
        buffers = (Buffer * len(selected))(*(Buffer(1, index - 1) for index in selected))
        pending = queue.Queue(maxsize=1024)
        dropped = next_buffer = 0
        block_ns = round(count * 1_000_000_000 / rate.value)
        first_sample_ns = None

        @BufferSwitch
        def capture(index, direct):
            nonlocal dropped, next_buffer, first_sample_ns
            if first_sample_ns is None:
                # WinMM, screen capture and ASIO share the Windows perf-counter clock.
                # The first delivered ASIO buffer begins roughly one buffer before the callback.
                first_sample_ns = time.perf_counter_ns() - block_ns
            sequence = next_buffer
            next_buffer += 1
            try:
                block = [c.string_at(buffer.address[index], count * 4) for buffer in buffers]
                pending.put_nowait((sequence, first_sample_ns, block))
            except queue.Full:
                dropped += 1

        @RateChanged
        def rate_changed(value):
            pass

        @Message
        def selectors(selector, value, msg, opt):
            if selector == 1:
                return int(value in (1, 2))
            return 2 if selector == 2 else 0

        @TimeSwitch
        def timed_capture(info, index, direct):
            capture(index, direct)
            return info

        callbacks = Callbacks(capture, rate_changed, selectors, timed_capture)
        check(19, (P, L, L, P), buffers, len(selected), count, c.byref(callbacks))
        try:
            filename = "zoom-l6-multitrack-float32.wav" if args.multitrack else "zoom-l6-float32.wav"
            progress = args.folder / "zoom-progress.json"
            control = args.folder / "zoom-channels.json"
            last_control = None
            sample_rate = round(rate.value)
            started = time.time()
            if args.activity:
                filename = progress.name
                output = ActivityTracks(args.folder, sample_rate, dict(zip(selected, channel_names)),
                                        threshold=10**(args.trigger_dbfs/20), preroll_frames=sample_rate//4)
            else:
                output = sf.SoundFile(args.folder / filename, mode="x", samplerate=sample_rate,
                                      channels=len(selected), format="RF64", subtype="FLOAT")
            with output as wav:
                timeline = AudioTimeline(wav, count, len(selected))

                def update_channels():
                    nonlocal last_control
                    try:
                        mtime = control.stat().st_mtime_ns
                        if mtime != last_control:
                            wav.set_disabled(set(json.loads(control.read_text(encoding="utf-8"))["disabled"]))
                            last_control = mtime
                    except (OSError, ValueError):
                        pass

                def report():
                    wav.flush()
                    peaks = timeline.peaks.tolist()
                    stats = {"frames": timeline.frames, "gap_frames": timeline.gap_frames,
                             "peak": max(peaks), "peaks": peaks, "dropped": dropped, "rate": rate.value,
                             "channels": selected, "channel_names": channel_names, "format": "ASIO Float32LSB",
                             "started": started, "file": filename, "first_sample_ns": timeline.first_sample_ns,
                             "take_offset_ns": None if args.take_start_ns is None or timeline.first_sample_ns is None
                             else timeline.first_sample_ns - args.take_start_ns}
                    if args.activity:
                        tracks = wav.snapshot()
                        stats.update(mode="activity", tracks=tracks, trigger_dbfs=args.trigger_dbfs,
                                     preroll_frames=wav.preroll_frames,
                                     peak=max((peak for index, peak in zip(selected, peaks)
                                               if index not in wav.disabled), default=0),
                                     bytes=4*sum(s["frames"]*len(track["channels"])
                                                 for track in tracks for s in track["segments"]))
                    part = progress.with_suffix(".tmp")
                    part.write_text(json.dumps(stats), encoding="utf-8")
                    try:
                        part.replace(progress)
                    except PermissionError:
                        pass
                    timeline.peaks.fill(0)

                if args.activity:
                    update_channels()
                check(7)
                next_report = time.monotonic()
                next_control = next_report
                try:
                    while True:
                        if args.activity and time.monotonic() >= next_control:
                            update_channels()
                            next_control = time.monotonic() + .1
                        try:
                            blocks = [pending.get(timeout=0.25)]
                            while len(blocks) < 16:
                                try:
                                    blocks.append(pending.get_nowait())
                                except queue.Empty:
                                    break
                            timeline.write(blocks)
                        except queue.Empty:
                            pass
                        if time.monotonic() >= next_report:
                            if (args.folder/"stop-take").exists() or (args.folder/"stop-audio").exists():
                                break
                            report()
                            next_report = time.monotonic() + 0.5
                finally:
                    check(8)
                    while not pending.empty():
                        timeline.write([pending.get_nowait()])
                    timeline.finish(next_buffer)
                    report()
        finally:
            check(20)
    finally:
        if asio:
            call(2, c.c_ulong)
        ole.CoUninitialize()


if __name__ == "__main__":
    try:
        main()
    except Exception as error:
        sys.exit(str(error))
