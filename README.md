# Schéma for MPC

Schéma runs on standalone MPC as a set of native plug-ins. Session and Audio Stack share the native editor. Session uses the pinned [Schéma Rust engine](https://github.com/domjancik/schema-rs) for lighting.

| Plug-in | Role |
| --- | --- |
| [Schéma Session](multi/README.md) | Lighting graph and fixture patch, Art-Net and USB-DMX, audio track taps, and browser-based Studio |
| [Schéma Audio Stack](audio/stack/README.md) | Playable instrument with editable audio graphs, modulation, and scopes |
| [Schéma Recorder](live-recorder/mpc-plugin/README.md) | Control and monitor the desktop Schéma recorder from the MPC |

The current build target is MPC standalone ARM32. The verified pilot is the Gen 1 MPC Key 37 on firmware 3.10.1.12. Other models and firmware are untested until a hardware result is recorded. See [build and release instructions](docs/mpc-releases.md) and the [compatibility table](docs/mpc-compatibility.md).

[Legacy plug-ins and development probes](docs/mpc-legacy.md) have their own installation guidance. The three packages above are the active release set.
