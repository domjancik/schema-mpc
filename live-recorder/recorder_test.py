"""Regression checks for adopting a live take and selecting archival inputs."""
import json
from pathlib import Path
import tempfile
import unittest

from recorder import Recorder


class RecorderTests(unittest.TestCase):
    def test_adopt_keeps_markers_and_uses_the_take_clock_for_late_midi(self):
        with tempfile.TemporaryDirectory() as root:
            folder = Path(root)
            (folder/"markers.jsonl").write_text('{"event":"start"}\n{"event":"marker"}\n{"event":"marker"}\n')
            recorder = Recorder(folder, folder, Path("unused"), archive_midi=True)
            recorder.archive_midi_message("Key 37", 0x643C90)
            recorder.midi_archive.close()
            self.assertEqual(recorder.marks, 2)
            row = json.loads((folder/"midi-events.jsonl").read_text())
            self.assertEqual(row["bytes"], [0x90, 0x3C, 0x64])
            self.assertGreaterEqual(row["offset_ns"], 0)

    def test_multitrack_is_opt_in_and_shares_the_take_anchor(self):
        with tempfile.TemporaryDirectory() as root:
            folder = Path(root)
            stereo = Recorder(folder, None, Path("unused"))
            stereo.take_start_ns = 12345
            self.assertNotIn("--multitrack", stereo.source_command("zoom"))
            multitrack = Recorder(folder, None, Path("unused"), multitrack=True)
            multitrack.take_start_ns = 12345
            command = multitrack.source_command("zoom")
            self.assertIn("--multitrack", command)
            self.assertEqual(command[command.index("--take-start-ns")+1], "12345")


if __name__ == "__main__":
    unittest.main()
