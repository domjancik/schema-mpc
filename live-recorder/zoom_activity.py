"""Latch Zoom mono inputs and stereo pairs into timestamped tracks on signal."""
from collections import deque
from dataclasses import dataclass, field

import numpy as np
import soundfile as sf


@dataclass
class InputTrack:
    channels: tuple[int, ...]
    name: str
    column: int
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
        self.inputs = []
        entries = list(channels.items())
        column = 0
        while column < len(entries):
            index, name = entries[column]
            following = entries[column+1:column+2]
            if name.endswith(" L") and following == [(index+1, name[:-1]+"R")]:
                self.inputs.append(InputTrack((index, index+1), name[:-2], column))
                column += 2
            else:
                self.inputs.append(InputTrack((index,), name, column))
                column += 1
        self.disabled = set()
        self.frames = 0

    def __enter__(self):
        return self

    def __exit__(self, *_):
        for track in self.inputs:
            track.close()

    def set_disabled(self, disabled):
        for track in self.inputs:
            if all(index in disabled for index in track.channels):
                track.close()
                track.history.clear()
                track.history_frames = 0
            else:
                for side, index in enumerate(track.channels):
                    if index in disabled and index not in self.disabled:
                        for block in track.history:
                            block[:, side] = 0
        self.disabled = set(disabled)

    def write(self, samples):
        for track in self.inputs:
            enabled = [index not in self.disabled for index in track.channels]
            if not any(enabled):
                continue
            channel = samples[:, track.column:track.column+len(enabled)]
            if not all(enabled):
                channel = channel.copy()
                channel[:, np.logical_not(enabled)] = 0
            self.write_track(track, channel)
        self.frames += len(samples)

    def write_track(self, track, samples):
        if track.writer is None:
            crossed = (np.isfinite(samples) & (np.abs(samples) >= self.threshold)).any(axis=1)
            if not crossed.any():
                track.remember(samples, self.preroll_frames)
                return
            onset = int(crossed.argmax())
            track.remember(samples[:onset], self.preroll_frames)
            trigger_frame = self.frames + onset
            channel_label = "-".join(f"{index:02d}" for index in track.channels)
            filename = f"zoom-ch{channel_label}-part{len(track.segments)+1:02d}.wav"
            track.writer = sf.SoundFile(self.folder/filename, mode="x", samplerate=self.rate,
                                        channels=len(track.channels), format="RF64", subtype="FLOAT")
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
            {"index": track.channels[0], "channels": list(track.channels), "name": track.name,
             "segments": [dict(s) for s in track.segments],
             "state": ("disabled" if all(index in self.disabled for index in track.channels) else
                       "recording" if track.writer is not None else "waiting")}
            for track in self.inputs
        ]
