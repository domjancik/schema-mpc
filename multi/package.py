"""Package the Key 37 plug-in with the relay for older Schéma builds."""

import json
from pathlib import Path
from zipfile import ZIP_DEFLATED, ZipFile

root = Path(__file__).resolve().parents[1]
pilot = root / "multi"
manifest = json.loads((pilot / "plugin/plugin.json").read_text(encoding="utf-8"))
plugin = pilot / "plugin/build" / f"{manifest['manufacturer']} - VST - {manifest['name']}"
version = manifest["version"]
output = pilot / f"schema-session-key37-{version}.zip"

with ZipFile(output, "w", compression=ZIP_DEFLATED, compresslevel=8) as archive:
    for file in sorted(plugin.rglob("*")):
        if file.is_file():
            archive.write(file, file.relative_to(plugin.parent).as_posix())
    archive.write(pilot / "README.md", "INSTALL.md")
    for name in ("mpc_project.py", "mpc_native_load.py", "Read-MpcText.ps1", "xpj_session.py"):
        archive.write(pilot / name, f"multi/{name}")
    for image in sorted((pilot / "project_landmarks").glob("*.png")):
        archive.write(image, f"multi/project_landmarks/{image.name}")
    archive.write(pilot / "schema-usb-dmx-relay", "USB-DMX/schema-usb-dmx-relay")
    for name in ("install-usb-dmx.sh", "schema-usb-dmx.service"):
        archive.write(root / "lighting" / name, f"USB-DMX/{name}")
    bridge = root / ".build/schema-pad-pocket"
    if bridge.is_file():
        archive.write(bridge, "Pocket/schema-pad-pocket")
        for name in ("run-pocket.sh", "README.md"):
            archive.write(pilot / "pad-pocket" / name, f"Pocket/{name}")
    archive.write(root / "sdk/LICENSE", "LICENSE-inMusic-SDK.txt")
    archive.write(root / "deps/schema-rs/LICENSE", "LICENSE-schema-rs.txt")

with ZipFile(output) as archive:
    if damaged := archive.testzip():
        raise RuntimeError(f"Damaged ZIP member: {damaged}")
    print(f"{output}: {len(archive.namelist())} files, {output.stat().st_size} bytes")
