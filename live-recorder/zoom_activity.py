"""Latch individual Zoom inputs into timestamped mono tracks on signal."""
from collections import deque
from dataclasses import dataclass, field

import numpy as np
import soundfile as sf


@dataclass
class InputTrack:
    index: int
    name: str
    history: deque = field(default_factory=deque)
    history_frames: int = 0
    segments: list = field(default_factory=list)
    writer: sf.SoundFile | None = None

    def close(self):
        if self.writer is not None:
            self.writer.close()
            self.writer = None

    def remember(self, samples, limit):
        if len(samples):
            self.history.append(samples.copy())
            self.history_frames += len(samples)
        while self.history_frames > limit:
            block = self.history.popleft()
            trim = min(len(block), self.history_frames - limit)
            self.history_frames -= trim
            if trim < len(block):
                self.history.appendleft(block[trim:])

    def append(self, samples):
        self.writer.write(samples)
        self.segments[-1]["frames"] += len(samples)


class ActivityTracks:
    def __init__(self, folder, rate, channels, *, threshold, preroll_frames):
        self.folder = folder
        self.rate = rate
        self.threshold = threshold
        self.preroll_frames = preroll_frames
        self.inputs = [InputTrack(index, name) for index, name in channels.items()]
        self.disabled = set()
        self.frames = 0

    def __enter__(self):
        return self

    def __exit__(self, *_):
        for track in self.inputs:
            track.close()

    def set_disabled(self, disabled):
        for track in self.inputs:
            if track.index in disabled and track.index not in self.disabled:
                track.close()
                track.history.clear()
                track.history_frames = 0
        self.disabled = set(disabled)

    def write(self, samples):
        for track, channel in zip(self.inputs, samples.T):
            if track.index not in self.disabled:
                self.write_track(track, channel)
        self.frames += len(samples)

    def write_track(self, track, samples):
        if track.writer is None:
            crossed = np.isfinite(samples) & (np.abs(samples) >= self.threshold)
            if not crossed.any():
                track.remember(samples, self.preroll_frames)
                return
            onset = int(crossed.argmax())
            track.remember(samples[:onset], self.preroll_frames)
            trigger_frame = self.frames + onset
            filename = f"zoom-ch{track.index:02d}-part{len(track.segments)+1:02d}.wav"
            track.writer = sf.SoundFile(self.folder/filename, mode="x", samplerate=self.rate,
                                        channels=1, format="RF64", subtype="FLOAT")
            track.segments.append({"file": filename, "start_frame": trigger_frame-track.history_frames,
                                   "trigger_frame": trigger_frame, "frames": 0})
            for block in track.history:
                track.append(block)
            track.history.clear()
            track.history_frames = 0
            samples = samples[onset:]
        track.append(samples)

    def flush(self):
        for track in self.inputs:
            if track.writer is not None:
                track.writer.flush()

    def snapshot(self):
        return [
            {"index": track.index, "name": track.name, "segments": [dict(s) for s in track.segments],
             "state": ("disabled" if track.index in self.disabled else
                       "recording" if track.writer is not None else "waiting")}
            for track in self.inputs
        ]
