import json
from pathlib import Path
import tempfile
import unittest
from zipfile import ZipFile

from release_packages import validate_package


class PackageValidationTest(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.path = Path(self.temp.name) / "session.zip"
        self.manifest = dict(name="Schéma Session", manufacturer="Schema Lab",
                             version="0.1.77", uid="ScSs", file32="VST/schema-session-arm32.so")

    def write_package(self, *, uid="ScSs", include_binary=True, binary_field="file32", binary_class=1):
        prefix = "Schema Lab - VST - Schéma Session/"
        with ZipFile(self.path, "w") as archive:
            archive.writestr(prefix + "plugin.json", json.dumps({**self.manifest, "uid": uid}))
            for member in ("version.xml", "Plugin Skins/TUI.json", "Plugin Skins/Q-Links.json"):
                archive.writestr(prefix + member, "{}")
            if include_binary:
                header = bytearray(20)
                header[:6] = b"\x7fELF" + bytes((binary_class, 1))
                header[18] = 40 if binary_class == 1 else 183
                archive.writestr(prefix + self.manifest[binary_field], header)

    def test_accepts_matching_installable_bundle(self):
        self.write_package()
        validate_package(self.path, self.manifest, "file32")

    def test_rejects_wrong_plugin_identity(self):
        self.write_package(uid="Test")
        with self.assertRaisesRegex(ValueError, "uid"):
            validate_package(self.path, self.manifest, "file32")

    def test_rejects_arm32_library_in_arm64_package(self):
        self.manifest["file64"] = self.manifest.pop("file32").replace("arm32", "arm64")
        self.write_package(binary_field="file64", binary_class=1)
        with self.assertRaisesRegex(ValueError, "architecture"):
            validate_package(self.path, self.manifest, "file64")

    def test_rejects_manifest_pointing_to_unbundled_architecture(self):
        self.manifest["file64"] = "VST/schema-session-arm64.so"
        self.write_package()
        with self.assertRaisesRegex(ValueError, "file64"):
            validate_package(self.path, self.manifest, "file32")

    def test_requires_binary_for_target(self):
        self.write_package(include_binary=False)
        with self.assertRaisesRegex(ValueError, "schema-session-arm32"):
            validate_package(self.path, self.manifest, "file32")


if __name__ == "__main__":
    unittest.main()
