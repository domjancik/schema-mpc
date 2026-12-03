# Schéma Audio fixed-voice instrument

**Legacy plug-in.** Use [Schéma Audio Stack](../stack/README.md) for new instruments. Keep this build for projects saved with the original plug-in.

Schéma Audio is a playable eight-voice synth for Gen 1 MPC standalone. It uses the MPC's normal Plugin track, pads, keys, sequencer, and Q-Links. It saves its settings with the project through VST state.

## Install and play

1. Copy `Schema Lab - VST - Schéma Audio` to the SD card's `VST2 Plugins` folder. Keep the folder name intact.
2. Enable External Plugin Support in Settings → Enhancements (Beta). Save the project and restart the MPC to discover a new plugin.
3. On a Plugin track select **Schema Lab → Schema Audio** and play a pad, a key, or a sequence. **Warm Keys** is the default program.

| Page | Controls |
| --- | --- |
| Sound | Two oscillator waveforms, Osc B transpose, pulse width, mix, Multiply, low-pass Tone, resonance, drive, spread and level |
| Envelope | Amplitude attack, decay, sustain and release |
| LFO | Pitch, Tone, Mix or Level target, depth, shape, and free rate or tempo division |
| MIDI | Pitch, Tone, Mix or Level target, depth, velocity, pressure or CC source, receive channel and pitch bend range |

The Sound page maps Q1–Q4 to Tone, Osc B mix, Multiply, and Level. Multiply crossfades the mix toward the product of both oscillator signals. Try tuning Osc B an octave down and raising Multiply for audible sidebands. Set a target and a nonzero depth before sending pressure or a controller. For lighting, add a Schéma Session Tap insert to the instrument track and use its level in the lighting Master.

This first instrument adapts Schéma's original VL.Audio oscillator, Add, and Multiply into a fixed synth voice with MPC MIDI and modulation. Sample playback, a sound graph editor, MIDI output, and pad LED control are future work.

## Build

Initialize the inMusic SDK submodule and install Python's Pillow and pyelftools. Build on Windows with Python and Zig.

```powershell
python sdk/tools/build.py audio/plugin --target arm32 --no-validate --zig zig
python -c "import sys; sys.path.insert(0,'sdk/tools'); import validate as v; v.REQUIRED_PLUGIN_KEYS=tuple(k for k in v.REQUIRED_PLUGIN_KEYS if k!='file64'); sys.exit(v.validate(sys.argv[1],None,True))" "audio/plugin/build/Schema Lab - VST - Schéma Audio"
python sdk/tools/package.py audio/plugin --out audio/plugin/build
```

The validator is run with the Gen 1 ARM32 manifest keys. The separate SDK package command also prints a notice about the absent ARM64 binary.
