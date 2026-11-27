# Key 37 Session Tap runtime cost

This measures the ARM build of Session 0.1.71 on the Gen 1 Key 37. The benchmark ran beside the MPC app in a fresh VST host for each condition. The benchmark's copy of the binary uses separate Pocket, meter, MIDI ownership, and lighting ownership names. The installed binary was checksum-verified before the run. The test leaves the MPC project, hardware output, and transport alone.

The host loaded 0, 1, 2, 4, or 8 Tap instances, then repeated the endpoint comparison with one Master. Each of three repetitions sampled 3.5 seconds with no audio callbacks and 3.5 seconds of stereo playback at 44.1 kHz and 128 frames per block. It drained the Tap meter datagrams locally and checked that every configured Tap sent the expected peak. Master output, Studio, and PCM streaming were off. The native plugin panel was closed.

Process CPU is reported as a percentage of one core and includes the host's scheduler and meter drain. Private RAM is `Private_Clean` plus `Private_Dirty` from `smaps_rollup`. PSS apportions shared resident pages. The idle condition measures the plugin workers in isolation from the audio callback. Playback deltas include the additional receiver work per Tap.

| Instances | Private RAM while playing | Idle CPU | Playback CPU | Idle voluntary switches/s | Threads, including the host |
|---|---:|---:|---:|---:|---:|
| Library loaded, no instances | 0.80 MiB | 0.00% | 0.86% | 0.29 | 1 |
| 1 Tap | 9.63 MiB | 0.17% | 1.46% | 50.57 | 4 |
| 2 Taps | 10.02 MiB | 0.32% | 1.89% | 100.85 | 7 |
| 4 Taps | 11.15 MiB | 0.66% | 2.60% | 201.14 | 13 |
| 8 Taps | 13.27 MiB | 1.21% | 4.03% | 402.27 | 25 |
| Master | 9.74 MiB | 1.17% | 2.49% | 70.85 | 4 |
| Master + 8 Taps | 13.79 MiB | 2.42% | 5.33% | 472.56 | 28 |

Adding eight Taps to one Master added a paired median of **4.05 MiB private RAM, 1.29% of one core idle, 2.84% during playback, 402 idle voluntary switches per second, and 24 worker threads**. That averages about 0.51 MiB and 0.36% of one core in playback per added Tap. Master and Tap have similar first-instance memory footprints. Every live round received 103 packets per Tap on average across its 3.5-second sample. [Raw CSV](key37-session-tap-cost.csv)

The same VST registers 1,327 controls, creates one Rust Session graph, and launches a control, output, and MIDI worker per instance. The role gates prevent Tap from driving Master output or MIDI, but all three workers stay resident. The inactive output and MIDI workers each poll about ten times a second. This accounts for roughly 20 of the 50 voluntary context switches per second added by each idle Tap.

The regular MPC app reported about 1.32 GiB PSS with the saved project open and about 313 MiB available system-wide at the time of inspection. That snapshot does not attribute memory to individual plugins. An earlier native Tap 2 editor open took 1.30 seconds with 1.12 seconds of main-thread CPU. That host UI cost is separate from leaving a Tap insert active. [Prior native editor trace](2026-11-27-key37-session-optimized-open-timing.csv)

Keep the existing Session VST identity for project compatibility. Split Tap and Master resource ownership internally, starting with making the MIDI and output workers Master-only. Measure again before consolidating the remaining meter worker or introducing a separate Tap VST. The native Tap editor is a separate target for UI simplification.
