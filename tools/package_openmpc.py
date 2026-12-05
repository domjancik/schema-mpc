"""Build and verify OpenMPC ZIPs from the exact two Schéma CI builds."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import sys

from release_packages import ROOT, sha256, validate_package

REPO = "domjancik/schema-mpc"
PRODUCTS = {"light", "input", "sound"}


def run_openmpc(tools, name, *args):
    subprocess.run(
        [sys.executable, str(tools / name), *map(str, args)],
        check=True,
        env={**os.environ, "PYTHONUTF8": "1"},
    )


def package(arm32, arm64, tools, output):
    output.mkdir(parents=True, exist_ok=True)
    if any(output.iterdir()):
        raise ValueError(f"Use an empty output directory: {output}")

    builds = [json.loads((directory / "build-manifest.json").read_text(encoding="utf-8"))
              for directory in (arm32, arm64)]
    for key in ("commit", "inmusic_sdk", "schema_rs"):
        if builds[0][key] != builds[1][key]:
            raise ValueError(f"Builds disagree on {key}")

    assets = []
    for directory, build, arch, binary in zip(
        (arm32, arm64), builds, ("armv7", "aarch64"), ("file32", "file64")
    ):
        target = "mpc-arm32" if arch == "armv7" else "mpc-arm64"
        if build["target"] != target:
            raise ValueError(f"{directory} is not a {target} build")
        definitions = json.loads((ROOT / f"targets/{target}.json").read_text(encoding="utf-8"))
        entries = {entry["file"]: entry for entry in build["packages"]}
        for plugin in definitions["plugins"]:
            product = plugin["id"]
            if product not in PRODUCTS:
                continue

            manifest = json.loads((ROOT / plugin["project"] / "plugin.json").read_text(encoding="utf-8"))
            version = manifest["version"]
            catalog_id = f"schema-{product}"
            archive_name = f"{catalog_id}-{version}-{target}.zip"
            archive = directory / archive_name
            if sha256(archive) != entries[archive_name]["sha256"]:
                raise ValueError(f"Checksum mismatch: {archive}")
            validate_package(archive, manifest, binary)

            notices = ["--extra", f"{ROOT / 'LICENSE'}:LICENSE",
                       "--extra", f"{ROOT / 'sdk/LICENSE'}:LICENSE-inMusic-SDK.txt"]
            if product == "light":
                notices += ["--extra", f"{ROOT / 'deps/schema-rs/LICENSE'}:LICENSE-schema-rs.txt"]
            run_openmpc(
                tools, "sdk_release.py", archive,
                "--version", version, "--id", catalog_id, "--asset-name", catalog_id,
                "--repo", REPO, "--license", "MIT", "-o", output, *notices,
            )
            asset = output / f"{catalog_id}-{version}-mpc-{arch}.zip"
            run_openmpc(
                tools, "catalog_check.py", asset, "--catalog", "--require-portable",
                "--expect-id", catalog_id, "--expect-repo", REPO,
            )
            assets.append(asset)

    (output / "SHA256SUMS.txt").write_text(
        "".join(f"{sha256(asset)}  {asset.name}\n" for asset in sorted(assets)), encoding="ascii"
    )


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--arm32", type=Path, required=True)
    parser.add_argument("--arm64", type=Path, required=True)
    parser.add_argument("--openmpc", type=Path, required=True, help="OpenMPC catalog checkout")
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    package(args.arm32.resolve(), args.arm64.resolve(), args.openmpc.resolve() / "tools", args.out.resolve())


if __name__ == "__main__":
    main()
