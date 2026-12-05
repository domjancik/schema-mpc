# Schéma for MPC

Schéma brings block-based sound and lighting to standalone MPC. Light and Sound share the native Stack editor. Light uses the [Schéma Rust engine](https://github.com/domjancik/schema-rs) for lighting.

| Plug-in | What it does |
| --- | --- |
| [Schéma Light](multi/README.md) | Lighting insert for stacking effects, patching fixtures, and sending Art-Net or USB-DMX. Includes browser-based Studio. |
| [Schéma Input](audio/input/README.md) | Stereo pass-through insert that publishes a track’s Peak and RMS to an Analysis Bus. |
| [Schéma Sound](audio/stack/README.md) | Playable instrument with editable audio graphs, modulation, scopes, and named block Exports. |
| [Schéma Recorder](live-recorder/mpc-plugin/README.md) | Companion insert for controlling the desktop recorder. |

**Drive lights from an audio track.** Insert Input on the source track and choose **Bus 1–8**. In Light, set a **Peak Power** or **RMS Power** block’s **Slot** to that number. Slot **0** measures Light’s own insert audio.

**Drive lights from a Sound block.** Assign the block an **Export** in Sound, then choose it in Light’s peak or RMS export block. Use Sound 0.1.17 or later for this connection.

## On the MPC

**Stack** edits the lighting graph directly on the MPC, with live block meters and Q-Link controls for the selected property.

![Lighting Stack with a branching lighting graph and live meters on the left, and Dim controls on the right](docs/evidence/2026-11-28-key37-session-0.1.73-mcp-stack.png)

**Patch** assigns fixture models and DMX addresses, and previews channel values before enabling output.

![Lighting Patch with a DMX channel preview and the selected fixture’s model, pixel count, and start address](docs/evidence/2026-11-30-key37-copycat-dmx-preview.png)

**Recorder** shows take status and capture sources, with controls to start, stop, or mark a take.

![Recorder connected and ready, with take controls and a list of capture sources](docs/evidence/key37-recorder-ready.png)

Schéma builds for standalone MPC ARM32 and ARM64. ARM64 packages are previews with hardware validation pending. The verified pilot is the Gen 1 MPC Key 37 on firmware 3.10.1.12. Other models and firmware are untested until a hardware result is recorded. See [build and release instructions](docs/mpc-releases.md) and the [compatibility table](docs/mpc-compatibility.md).

[Download Schéma for MPC 0.2.0](https://github.com/domjancik/schema-mpc/releases/tag/schema-mpc-v0.2.0) for a native install. For Plugin Manager, use the portable ZIP for [Light](https://github.com/domjancik/schema-mpc/releases/tag/schema-light-v0.1.0), [Input](https://github.com/domjancik/schema-mpc/releases/tag/schema-input-v0.1.0), or [Sound](https://github.com/domjancik/schema-mpc/releases/tag/schema-sound-v0.1.17).

**Existing Schéma Session projects** still use Session from the archived releases. Light and Input have new VST IDs. To move a project to the split, add Light for the graph and patch, then add Input to each source track and select the matching bus. Keep a copy of the original project and plug-in. See [legacy plug-ins](docs/mpc-legacy.md).

The original Light, Input, and Sound code and their shared components are under the [MIT License](LICENSE). The SDK and Rust engine retain their own notices. Recorder and historical probes are outside this license grant.

## Support

[Support Schéma development on Ko-fi](https://ko-fi.com/domjancik)
