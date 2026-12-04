# Schéma for MPC

Schéma runs on standalone MPC as a set of native plug-ins. Session and Sound share the native editor. Session uses the pinned [Schéma Rust engine](https://github.com/domjancik/schema-rs) for lighting.

| Plug-in | Role |
| --- | --- |
| [Schéma Session](multi/README.md) | Lighting graph and fixture patch, Art-Net and USB-DMX, audio track taps, and browser-based Studio |
| [Schéma Sound](audio/stack/README.md) | Playable instrument with editable audio graphs, modulation, and scopes |
| [Schéma Recorder](live-recorder/mpc-plugin/README.md) | Control and monitor the desktop Schéma recorder from the MPC |

## On the MPC

**Stack** edits the lighting graph directly on the MPC, with live block meters and Q-Link controls for the selected property.

![Session Stack with a branching lighting graph and live meters on the left, and Dim controls on the right](docs/evidence/2026-11-28-key37-session-0.1.73-mcp-stack.png)

**Patch** assigns fixture models and DMX addresses, and previews channel values before enabling output.

![Session Patch with a DMX channel preview and the selected fixture’s model, pixel count, and start address](docs/evidence/2026-11-30-key37-copycat-dmx-preview.png)

**Recorder** shows take status and capture sources, with controls to start, stop, or mark a take.

![Recorder connected and ready, with take controls and a list of capture sources](docs/evidence/key37-recorder-ready.png)

Schéma builds for standalone MPC ARM32 and ARM64. ARM64 packages are previews with hardware validation pending. The verified pilot is the Gen 1 MPC Key 37 on firmware 3.10.1.12. Other models and firmware are untested until a hardware result is recorded. See [build and release instructions](docs/mpc-releases.md) and the [compatibility table](docs/mpc-compatibility.md).

[ARM32 release](https://github.com/domjancik/schema-mpc/releases/latest) · [ARM64 preview](https://github.com/domjancik/schema-mpc/releases/tag/mpc-arm64-v0.1.0)

[Legacy plug-ins and development probes](docs/mpc-legacy.md) have their own installation guidance. The three packages above are the active release set.

## Support

[Support Schéma development on Ko-fi](https://ko-fi.com/domjancik)
