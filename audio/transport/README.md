# Key 37 PCM transport pilot

This pilot carries stereo float32 waveforms. Session OSC taps continue to carry only peak or control values. The PCM path can write the complete received stereo stream to RF64 WAV and send sampled PCM windows into standalone desktop Schéma for analysis. The live MPC package and desktop engine remain unchanged until the pilot is enabled in a candidate build.

## Source and receiver

Enable the candidate by adding a single line to the Session package's Content/pcm-spike.txt.

    192.168.1.106 19112 1

The fields are desktop IPv4, UDP port, and the Session Tap role (1–8). Load one instance of the selected Tap in the MPC project and start playback. Remove the config and reload the plugin to disable the pilot. The file is absent in the normal package.

The callback copies the selected Tap's stereo input into a fixed queue after the existing live clock guard has admitted playback. A mono source is copied to both channels. Paused, stopped, and offline-render callbacks do not transmit. The callback advances to a new epoch on resume, a sample-rate change, or loss of sender admission. A dedicated worker drains the queue to a nonblocking socket. Session's graph worker and its USB-DMX output do not perform these writes. A duplicate Tap instance cannot acquire the sender lock.

The audio-side queue has eight fixed blocks with lock-free indices, takes no locks, does no allocation, and never touches a socket. On overrun it drops a whole block and advances the sample clock. The sender discards a block if the socket cannot accept it immediately. There is no retransmission backlog.

The pilot uses unicast IPv4 UDP and one active Tap. Each 1,048-byte datagram has a 24-byte header followed by 128 interleaved stereo IEEE float32 frames. All numeric fields are little-endian. The header holds the SCP1 magic, a nonzero session epoch, the first frame's 64-bit sample index, sample rate, frame count (128), channel count (2), and reserved flags (0). At 48 kHz this is 375 packets/s and about 3.14 Mbit/s before UDP/IP overhead. The receiver accepts only the specified source IP and writes to a new directory. It can restore short packet reordering, fill missing intervals with silence, and separate large clock jumps or epoch changes into new files. It writes aggregate counts and per-file sample clocks and desktop receipt times at stop.

## Desktop bench

Point the receiver at a standalone local Schéma engine. The bridge decodes each datagram, records both channels, and supplies up to 30 updates/s of left-channel samples to the chosen audio slot. Use Create.Audio.Input with Index set to that slot, followed by Convert.Audio.Meter. With Gain set to 1 it reports the received input level. A silent block replaces the last value after 400 ms without ordered samples. The RF64 files retain both channels and full sample timing, including inserted silence for short known gaps.

    python audio/transport/receive_pcm.py .build/pcm-take --desktop-url http://127.0.0.1:19141 --desktop-slot 2

The engine advances at its graph cadence and consumes at most 256 samples per evaluation. This is a PCM source for sampled graph analysis. Continuous audio playback or audio-rate desktop DSP needs its own audio callback consumer. That consumer will need a bounded playout buffer and source/sink clock drift handling. The recording sink already runs independently of Studio's HTTP cadence.

When testing the Key 37 opt-in build on the LAN, bind to the desktop's LAN address with --bind, set --peer to the Key 37 address, and use UDP 19112. Keep the desktop API on localhost. An optional --stop-file provides graceful close from a recorder controller.

## Verification

Locally, the Cortex-A17 ARM cross-build accepted the native sender, including the lock-free callback queue. The Windows C++ build tested partial host blocks, interleaving, queue overrun, and the continued sample clock. Its binary wire output decoded sample-for-sample with the Python receiver. Receiver tests cover malformed PCM, reordering, loss, stale epochs and restart. The native Linux sender passed loopback tests for pause silence, resume, changing rate, and changing sender admission.

An isolated desktop engine and UDP receiver passed 120 synthetic blocks over loopback. Schéma evaluated RMS 0.50, then 0.25 after the epoch changed. It went to zero when input expired. Both stereo RF64 files retained independent channels and a sample of −1.25 without clipping. The hooked ARM Session source cross-compiled without warnings. The candidate has not been loaded on the Key 37. Verify its CPU cost and recoverability on the physical unit after the recording and in a separate test project.
