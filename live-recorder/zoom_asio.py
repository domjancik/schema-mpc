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


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--probe", action="store_true")
    parser.add_argument("--folder", type=pathlib.Path)
    parser.add_argument("--driver", default="ZOOM L6max ASIO Driver")
    parser.add_argument("--channels", default="")
    args = parser.parse_args()
    if not args.probe and args.folder is None:
        parser.error("--folder is required when recording")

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
        selected = [int(x) for x in args.channels.split(",")] if args.channels else list(range(inputs.value - 1, inputs.value + 1))
        if not selected or any(index < 1 or index > len(channels) or channels[index - 1]["sample_type"] != 19 for index in selected):
            raise RuntimeError("Selected Zoom inputs must provide native ASIO Float32LSB (type 19)")
        minimum, maximum, preferred, step = L(), L(), L(), L()
        check(11, (P, P, P, P), c.byref(minimum), c.byref(maximum), c.byref(preferred), c.byref(step))
        count = preferred.value
        buffers = (Buffer * len(selected))(*(Buffer(1, index - 1) for index in selected))
        pending = queue.Queue(maxsize=1024)
        dropped = 0

        @BufferSwitch
        def capture(index, direct):
            nonlocal dropped
            try:
                pending.put_nowait([c.string_at(buffer.address[index], count * 4) for buffer in buffers])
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
            path = args.folder / "zoom-l6-float32.wav"
            with sf.SoundFile(path, mode="x", samplerate=round(rate.value), channels=len(selected), format="RF64", subtype="FLOAT") as wav:
                check(7)
                frames, peak, next_report = 0, 0.0, 0.0
                started = time.time()
                try:
                    while True:
                        try:
                            blocks = [pending.get(timeout=0.25)]
                            while len(blocks) < 16:
                                try:
                                    blocks.append(pending.get_nowait())
                                except queue.Empty:
                                    break
                            data = np.concatenate([np.column_stack([np.frombuffer(raw, dtype="<f4") for raw in block])
                                                   for block in blocks])
                            wav.write(data)
                            frames += len(data)
                            peak = max(peak, float(np.max(np.abs(data))))
                        except queue.Empty:
                            pass
                        if time.monotonic() >= next_report:
                            if (args.folder/"stop-take").exists() or (args.folder/"stop-audio").exists():
                                break
                            wav.flush()
                            stats = {"frames": frames, "peak": peak, "dropped": dropped, "rate": rate.value,
                                     "channels": selected, "format": "ASIO Float32LSB", "started": started}
                            part = args.folder / "zoom-progress.tmp"
                            part.write_text(json.dumps(stats), encoding="utf-8")
                            try:
                                part.replace(args.folder / "zoom-progress.json")
                            except PermissionError:
                                pass
                            peak, next_report = 0.0, time.monotonic() + 0.5
                finally:
                    check(8)
                    while not pending.empty():
                        block = pending.get_nowait()
                        wav.write(np.column_stack([np.frombuffer(raw, dtype="<f4") for raw in block]))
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
