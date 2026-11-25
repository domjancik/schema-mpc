# Schéma Session for MPC Key 37

Schema Session combines up to eight audio track taps, a lighting Master with an on-device editor, and Studio hosted by the VST2 insert. The Gen 1 MPC Key 37 pilot targets firmware 3.10.1.12 and supports Art-Net and an FT232R USB-DMX relay.

- [Installation and Studio pairing](multi/README.md)
- [Schéma Audio Stack instrument and editor](audio/stack/README.md)
- [Schéma Audio fixed-voice pilot](audio/plugin/README.md)
- [Hardware verification and remote viewer screenshots](docs/studio-address.md)
- [Key 37 tap scaling results](docs/tap-scaling.md)
- [Key 37 stack touch test and dark grid wireframe](docs/key37-stack-touch.md)

## Build on Windows

Initialize the pinned inMusic SDK and Schéma engine submodules. Use PowerShell 7, Python with Pillow and pyelftools, Zig, and Rust with the `armv7-unknown-linux-gnueabihf` target.

```powershell
git submodule update --init --recursive
rustup target add armv7-unknown-linux-gnueabihf
python -m pip install Pillow pyelftools
./multi/Build-Key37.ps1
python multi/package.py
```

The build accepts `-Python` and `-Zig` for explicit executable paths. It runs the native C++ checks, produces the ARM VST and relay, and validates the skin and SD layout. Packaging writes a ZIP beneath `multi/`.

```powershell
cargo test --locked --manifest-path multi/worker/Cargo.toml --target-dir .build/rust
```
