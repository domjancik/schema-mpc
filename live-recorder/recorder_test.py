"""Regression checks for adopting a live take and selecting archival inputs."""
import json
from pathlib import Path
import tempfile
import unittest

from recorder import Recorder


class RecorderTests(unittest.TestCase):
    def test_camera_status_reports_the_finalized_path_after_cleanup(self):
        with tempfile.TemporaryDirectory() as root:
            folder = Path(root)
            (folder/"c922-finalized.mkv").write_bytes(b"saved")
            recorder = Recorder(folder, folder, Path("unused"))
            recorder.stopped = 1
            source = next(row for row in recorder.status()["sources"] if row["id"] == "c922")
            self.assertEqual((source["file"], source["state"], source["bytes"]),
                             ("c922-finalized.mkv", "Saved", 5))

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

    def test_activity_channel_selection_updates_live_take_and_next_take(self):
        with tempfile.TemporaryDirectory() as root:
            folder = Path(root)
            recorder = Recorder(folder, None, Path("unused"), zoom_activity=True, zoom_disabled={1, 2})
            self.assertIn("--activity", recorder.source_command("zoom"))
            self.assertEqual(recorder.select_zoom_channel(0, True), 404)
            self.assertEqual(recorder.select_zoom_channel(3, False), 200)
            recorder.folder = folder
            recorder.started = 1
            recorder.write_zoom_selection(recorder.zoom_disabled)
            self.assertEqual(recorder.select_zoom_channel(2, True), 200)
            self.assertEqual(json.loads((folder/"zoom-channels.json").read_text()), {"disabled": [1, 3]})
            self.assertEqual(recorder.zoom_disabled, {1, 3})
            recorder.stopping = True
            self.assertEqual(recorder.select_zoom_channel(4, False), 409)


if __name__ == "__main__":
    unittest.main()
