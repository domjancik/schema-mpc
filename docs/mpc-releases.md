# Building and releasing Schéma for MPC

The repository contains Light in `multi/plugin`, Input in `audio/input`, Sound in `audio/stack`, and Recorder in `live-recorder/mpc-plugin`. Build targets live in `targets/mpc-arm32.json` and `targets/mpc-arm64.json`. New build targets can carry another ABI and share the same plug-in IDs. Store verified hardware and firmware combinations separately from the build jobs.

## Local build

Use PowerShell 7 on Windows. From a clean checkout with Python 3.12.8 and rustup installed, run the same build entry point as CI.

```powershell
git submodule update --init --recursive
python -m pip install -r tools/requirements-mpc.txt
$env:RUSTUP_TOOLCHAIN = '1.88.0'
rustup toolchain install $env:RUSTUP_TOOLCHAIN --profile minimal --target armv7-unknown-linux-gnueabihf
$zigPath = python -c "import pathlib, ziglang; print(pathlib.Path(ziglang.__file__).with_name('zig.exe'))"
./tools/Build-Mpc.ps1 -Zig $zigPath -Output .build/release
```

For ARM64, install Rust target `aarch64-unknown-linux-gnu` and pass `-Target mpc-arm64` to the build script. Choose a fresh output directory for each candidate. The suite build runs package, skin, XPJ, Light worker, Input pass-through, Sound graph, and Recorder protocol tests. It validates each native ARM bundle and creates one ZIP per plug-in, a SHA-256 list, and a manifest that records the source and submodule commits. The manifest records provenance for a clean CI checkout. Local uncommitted source changes are outside that provenance.

The existing Key 37 build scripts remain available for work on a single plug-in. For new release ZIPs, use the suite build. Each ZIP contains the MPC folder, install notes, and applicable dependency notices.

## GitHub setup

Use this checkout and Git history for `domjancik/schema-mpc`. On GitHub, make `main` the default branch and require the MPC build check before merging. Restrict `mpc-v*` and `mpc-arm64-v*` tags to release maintainers and enable immutable releases before publishing. Pull requests and builds run on hosted runners with read-only permissions and no MPC network access. The draft job can write releases, and it only runs for release tags.

## Release a candidate

1. Update each changed plug-in's version in its manifest. Preserve its VST UID and project-state compatibility. The suite tag has its own version, for example `mpc-v0.1.0`.
2. Tag an approved commit on `main` and push the tag. GitHub Actions builds the packages once and attaches them to a draft GitHub Release.
3. Download the draft assets and verify the ZIPs against `SHA256SUMS.txt`. Install those ZIPs on a dedicated hardware test project. Restart and check discovery, load a previously saved project, then save and reload again.
4. Smoke-test each plug-in on the target firmware. In Light, verify Stack navigation, Q-Links and output. In Input, verify stereo pass-through, bus delivery and project recall. In Sound, verify note playback, sustained sound and graph edits. In Recorder, verify connection and a short Start/Stop take. Compare editor-open time, memory and playback with the previous release when changing the skin or audio path.
5. Record the model, firmware, package versions, checksums, results and known limitations in the draft. Publish the same draft assets after review. If a package changes after testing, issue a fresh candidate tag and repeat the hardware check.

For an ARM64 build without hardware sign-off, use an `mpc-arm64-v*` tag and publish the verified draft as a GitHub prerelease. State the checks completed and mark the hardware compatibility as untested.

To roll back, install the previous verified ZIP and reopen a project copy saved with it. Keep legacy plug-in bundles for sessions that depend on their IDs.


## OpenMPC releases

Convert the two CI artifact folders from the same commit into OpenMPC packages:

```powershell
python tools/package_openmpc.py --arm32 .build/release-arm32 --arm64 .build/release-arm64 --openmpc .build/openmpc-catalog --out .build/openmpc
```

Use the current OpenMPC catalog checkout. The script checks the CI SHA-256 and runs the catalog validator for each product and architecture. Attach each product’s ARMv7 and AArch64 ZIPs to its own release tag, such as `schema-light-v0.1.0`. The catalog matches `schema-light-*-mpc-armv7.zip` and pairs the AArch64 asset on the same release. Input and Sound follow the same pattern.
