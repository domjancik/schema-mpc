"""Assemble and verify SD-installable ZIPs for an MPC build target."""

import argparse
from hashlib import file_digest
import json
from pathlib import Path
import subprocess
from zipfile import ZIP_DEFLATED, ZipFile

ROOT = Path(__file__).resolve().parents[1]
IDENTITY = ("name", "manufacturer", "version", "uid")


def bundle_name(manifest):
    return f"{manifest['manufacturer']} - VST - {manifest['name']}"


def validate_package(path, expected, binary_field):
    prefix = bundle_name(expected) + "/"
    with ZipFile(path) as archive:
        names = archive.namelist()
        if len(names) != len(set(names)) or archive.testzip() is not None:
            raise ValueError(f"{path.name}: duplicate members or damaged ZIP")
        manifest = json.loads(archive.read(prefix + "plugin.json"))
        other_field = "file32" if binary_field == "file64" else "file64"
        if other_field in manifest:
            raise ValueError(f"{path.name}: unexpected {other_field} in single-architecture bundle")
        for key in (*IDENTITY, binary_field):
            if manifest.get(key) != expected[key]:
                raise ValueError(f"{path.name}: unexpected {key}")
        binary = expected[binary_field]
        for member in (binary, "version.xml",
                       "Plugin Skins/TUI.json", "Plugin Skins/Q-Links.json"):
            if prefix + member not in names:
                raise ValueError(f"{path.name}: missing {member}")
        binaries = [binary, *(name[len(prefix):] for name in names
                             if name in {prefix + "Content/schema-pad-pocket",
                                         prefix + "Content/schema-pocket-lights"})]
        elf_class, machine = (2, 183) if binary_field == "file64" else (1, 40)
        for binary in binaries:
            with archive.open(prefix + binary) as library:
                header = library.read(20)
            if (header[:6] != b"\x7fELF" + bytes((elf_class, 1))
                    or int.from_bytes(header[18:20], "little") != machine):
                raise ValueError(f"{path.name}: wrong ELF architecture for {binary}")


def git_sha(*args):
    return subprocess.check_output(["git", *args], cwd=ROOT, text=True).strip()


def sha256(path):
    with path.open("rb") as file:
        return file_digest(file, "sha256").hexdigest()


def package_suite(target, output):
    binary_field = target["binaryField"]
    assets = []
    other_field = "file32" if binary_field == "file64" else "file64"
    output.mkdir(parents=True, exist_ok=True)
    if any(output.iterdir()):
        raise ValueError(f"Use an empty output directory: {output}")
    for plugin in target["plugins"]:
        project = ROOT / plugin["project"]
        manifest = json.loads((project / "plugin.json").read_text(encoding="utf-8"))
        if manifest["uid"] != plugin["uid"]:
            raise ValueError(f"Plug-in ID changed for {plugin['id']}")
        folder = bundle_name(manifest)
        build = project / "build" / folder
        if not build.is_dir():
            raise FileNotFoundError(build)
        name = f"schema-{plugin['id']}-{manifest['version']}-{target['target']}.zip"
        path = output / name
        with ZipFile(path, "x", ZIP_DEFLATED, compresslevel=8) as archive:
            for file in sorted(build.rglob("*")):
                if file.is_file() and file.relative_to(build).as_posix() != manifest.get(other_field):
                    archive.write(file, file.relative_to(build.parent).as_posix())
            archive.writestr("INSTALL.md", f"Copy the folder `{folder}` into `VST2 Plugins` on your MPC drive. "
                             "Enable External Plugin Support, save your project, and restart the MPC if needed.\n")
            archive.write(ROOT / plugin["guide"], "README.md")
            archive.write(ROOT / "sdk/LICENSE", "LICENSE-inMusic-SDK.txt")
            if plugin["id"] in {"light", "input", "sound"}:
                archive.write(ROOT / "LICENSE", "LICENSE")
            if plugin["id"] == "light":
                archive.write(ROOT / "deps/schema-rs/LICENSE", "LICENSE-schema-rs.txt")
        validate_package(path, manifest, binary_field)
        assets.append({"file": name, "sha256": sha256(path), "uid": manifest["uid"],
                       "version": manifest["version"]})
        print(path)
    return {
        "commit": git_sha("rev-parse", "HEAD"),
        "inmusic_sdk": git_sha("rev-parse", "HEAD:sdk"),
        "schema_rs": git_sha("rev-parse", "HEAD:deps/schema-rs"),
        "target": target["target"],
        "packages": assets,
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--target", default="mpc-arm32", choices=("mpc-arm32", "mpc-arm64"))
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    target = json.loads((ROOT / "targets" / f"{args.target}.json").read_text(encoding="utf-8"))
    manifest = package_suite(target, args.out.resolve())
    args.out.joinpath("build-manifest.json").write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")
    args.out.joinpath("SHA256SUMS.txt").write_text(
        "".join(f"{package['sha256']}  {package['file']}\n" for package in manifest["packages"]), encoding="ascii"
    )


if __name__ == "__main__":
    main()
