import json
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

from camera_finalize import finalize_camera


@unittest.skipUnless(shutil.which("ffmpeg"), "FFmpeg is required")
class CameraFinalizeTests(unittest.TestCase):
    def make_video(self, path, color):
        subprocess.run([
            "ffmpeg", "-nostdin", "-v", "error", "-f", "lavfi",
            "-i", f"color={color}:s=32x32:r=5:d=1", "-c:v", "libx264",
            "-pix_fmt", "yuv420p", str(path),
        ], check=True)

    def test_finalizes_video_updates_take_and_removes_source(self):
        with tempfile.TemporaryDirectory() as directory:
            folder = Path(directory)
            source = folder / "c922.mkv"
            self.make_video(source, "red")
            take = folder / "take.json"
            take.write_text(json.dumps({"source_files": [{"file": source.name, "created_local": "original"}]}))

            final = finalize_camera(folder)
            self.assertEqual(final, folder / "c922-finalized.mkv")
            self.assertTrue(final.is_file())
            self.assertFalse(source.exists())
            self.assertEqual(json.loads(take.read_text())["source_files"],
                             [{"file": final.name, "created_local": "original"}])
            self.assertEqual(finalize_camera(folder), final)

    def test_retains_source_if_existing_final_video_is_different(self):
        with tempfile.TemporaryDirectory() as directory:
            folder = Path(directory)
            source, final = folder / "c922.mkv", folder / "c922-finalized.mkv"
            self.make_video(source, "red")
            self.make_video(final, "blue")
            original_final = final.read_bytes()

            with self.assertRaisesRegex(ValueError, "does not match"):
                finalize_camera(folder)
            self.assertTrue(source.is_file())
            self.assertEqual(final.read_bytes(), original_final)
