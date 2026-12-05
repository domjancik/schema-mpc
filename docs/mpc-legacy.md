# Legacy plug-ins and hardware probes

**Schéma Lighting 0.3.0** is the standalone lighting predecessor. New projects use Schéma Light. Keep the original Lighting package and folder name when opening projects that used it. Shared USB-DMX and skin sources remain under `lighting/` because Light builds them.

**Schéma Audio** is the fixed eight-voice instrument in `audio/plugin/`. New instrument projects use Schéma Sound. Keep the fixed instrument for saved instruments and projects that depend on its VST identity. The two instruments have separate plug-in IDs and state formats.

**Schema Touch Probe** and **Schema Network Probe** are for device diagnostics. Keep them available for repro projects. They are outside the normal suite build, along with SDK probes and benchmarking harnesses.

The compatibility packages should be labeled Legacy and kept separate from active releases. Preserve the original ZIPs and their checksums.

Archived package checksums

```text
5664a9c38f5e3c760cda537997b23fc48639519c6d192c66881775852efa4a6c  schema-audio-0.1.0-mpc.zip
a803ac19c87fef3c238781fe16e9c402d2d756c4e54f49ba9fa8bce35c4e92fc  schema-audio-key37-0.1.1.zip
e3f670f151017dfff686d309aae87d80cdccd027049a1fee05677dfe5a9f5236  schema-mpc-key37-0.3.0.zip
```

## Schéma Session

The original Master/Tap effect remains in the [ARM32 archive](https://github.com/domjancik/schema-mpc/releases/tag/mpc-v0.1.0) and [ARM64 archive](https://github.com/domjancik/schema-mpc/releases/tag/mpc-arm64-v0.1.0). Keep it for older projects. New projects use Light and Input.
