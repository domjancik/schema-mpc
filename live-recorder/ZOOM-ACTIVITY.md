# Zoom L6max signal-triggered tracks

The recorder's **Zoom L6max recording inputs** panel shows each input as Off, Ready, Waiting or Recording. Enabled inputs wait for a sample at or above −55 dBFS, keep up to 250 ms of preceding audio, and continue to record through silence. Off closes the track with its recorded audio intact. Switching it back on rearms the input for a new segment. Choices carry across takes until the recorder restarts.

The local launcher starts this mode with In 1 and In 2 unchecked for loopback. The controls affect capture to disk. Any loopback mixed into the Zoom's Master can still be present in Master L/R. Use the mixer's routing to control which inputs are in the master.

Tracks are mono 48 kHz RF64 WAV files with native 32-bit float audio, named `zoom-chNN-partNN.wav`. Inputs that never reach the threshold create no file. `zoom-progress.json` records channel names and per-file frame counts. For alignment, use `take_offset_ns / 1e9 + start_frame / rate` seconds after take start. `trigger_frame` identifies the threshold-crossing sample before accounting for pre-roll. All frame offsets are relative to the first captured ASIO buffer.

`recorder.py --zoom-activity --zoom-disabled 1,2` enables the feature. The previous interleaved `--multitrack` mode and default Master L/R mode remain available for other launchers.
