from pathlib import Path
import tempfile
import unittest

import numpy as np
import soundfile as sf

from zoom_activity import ActivityTracks


class ZoomActivityTests(unittest.TestCase):
    def test_stereo_input_latches_as_one_file_and_respects_individual_disarm(self):
        with tempfile.TemporaryDirectory() as root:
            folder = Path(root)
            with ActivityTracks(folder, 100, {5: "In 5 L", 6: "In 5 R"},
                                threshold=.1, preroll_frames=2) as tracks:
                tracks.set_disabled({5})
                tracks.write(np.array([[.9, .02], [.8, .03]], dtype=np.float32))
                self.assertEqual(list(folder.glob("*.wav")), [])
                tracks.write(np.array([[.7, .5], [.6, 0]], dtype=np.float32))
                tracks.set_disabled(set())
                tracks.write(np.array([[.1, .05]], dtype=np.float32))
                tracks.set_disabled({5, 6})
                tracks.write(np.ones((2, 2), dtype=np.float32))
                track, = tracks.snapshot()
                self.assertEqual(track["channels"], [5, 6])
                self.assertEqual(track["state"], "disabled")
                segment, = track["segments"]
                self.assertEqual((segment["start_frame"], segment["trigger_frame"], segment["frames"]), (0, 2, 5))
            audio, _ = sf.read(folder/segment["file"], dtype="float32", always_2d=True)
            np.testing.assert_allclose(audio, [[0, .02], [0, .03], [0, .5], [0, 0], [.1, .05]])

    def test_latches_trigger_until_explicitly_disabled_with_aligned_segments(self):
        with tempfile.TemporaryDirectory() as root:
            folder = Path(root)
            with ActivityTracks(folder, 100, {1: "Loopback", 2: "Input", 3: "Idle"},
                                threshold=.1, preroll_frames=2) as tracks:
                tracks.set_disabled({1})
                tracks.write(np.array([[.8, .02, 0], [.8, .03, 0], [.8, .04, 0]], dtype=np.float32))
                self.assertEqual(list(folder.glob("*.wav")), [])
                tracks.write(np.array([[.8, .05, 0], [.8, .4, 0], [.8, 0, 0]], dtype=np.float32))
                tracks.write(np.zeros((2, 3), dtype=np.float32))
                state = tracks.snapshot()
                self.assertEqual([item["state"] for item in state], ["disabled", "recording", "waiting"])
                first = state[1]["segments"][0]
                self.assertEqual((first["start_frame"], first["trigger_frame"], first["frames"]), (2, 4, 6))
                tracks.set_disabled({1, 2})
                tracks.write(np.ones((3, 3), dtype=np.float32) * [.8, .9, 0])
                tracks.set_disabled({1})
                tracks.write(np.array([[.8, 0, 0], [.8, .6, 0]], dtype=np.float32))
                second = tracks.snapshot()[1]["segments"][1]
                self.assertEqual((second["start_frame"], second["trigger_frame"], second["frames"]), (11, 12, 2))
            samples, rate = sf.read(folder / first["file"], dtype="float32")
            self.assertEqual(rate, 100)
            np.testing.assert_allclose(samples, [.04, .05, .4, 0, 0, 0])
            self.assertEqual(len(list(folder.glob("*.wav"))), 2)
