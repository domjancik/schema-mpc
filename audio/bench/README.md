# Schéma audio graph benchmark on Key 37

The spike loads the actual Schéma Rust `model::Stack`, edits an LFO through `Node::find_mut`, and compiles that graph into the same fixed-size postorder plan that Audio Stack's C++ renderer already accepts. It publishes the plan using the plugin's existing mailbox. The benchmark drives the production `SchemaAudioStack::process` body with preallocated PCM buffers and MIDI voices. Both plan paths and the optional Rust callback wrapper must produce sample-identical stereo buffers.

## Key 37 measurements, 2026-11-25

ARMv7 Key 37 with the performance governor and the MPC application running. The standalone harness exercised 4- and 16-block graphs, one and eight voices, and 64-, 128-, and 256-sample buffers at 48 kHz. It rotated three variants and ran three rounds of 2,400 timed callbacks per workload per variant, after 80 warm-up buffers each. Feedback was on. The measurements are wall-clock time for the plugin processing body, without ALSA scheduling or the MPC mixer. The Rust graph model came from the pinned `schema-rs` revision `366084c` with the working Session engine patch already applied.

| 128 samples, eight voices | C++ p50 / p99 | Rust graph + C++ p50 / p99 | Rust bridge + C++ p50 / p99 |
| --- | ---: | ---: | ---: |
| 4 blocks | 0.299 / 0.512 ms | 0.300 / 0.519 ms | 0.299 / 0.529 ms |
| 16 blocks | 1.146 / 1.530 ms | 1.136 / 1.520 ms | 1.134 / 1.538 ms |

Values are medians of the three run percentiles. The 128-sample deadline is 2.667 ms. Across all workloads, the hybrid's median was within 0.9% of the C++ baseline. The optional Rust callback bridge was within 1.1%. Isolated wall-clock stalls crossed the synthetic deadline in 25 C++, 29 hybrid and 26 bridged callbacks out of 86,400 each. The harness did not measure device dropouts.

| Set one LFO rate and compile off the audio thread | C++ p50 / p99 | Rust graph, compile and C++ plan conversion p50 / p99 |
| --- | ---: | ---: |
| 4 blocks | 1.17 / 1.46 µs | 3.50 / 7.58 µs |
| 16 blocks | 2.33 / 2.92 µs | 9.33 / 36.16 µs |

The edit timing excludes document import, undo/history, Studio updates, and project save. The spike shares the graph representation and exercises property edits. The C++ DSP is common to all runs. A Rust DSP implementation and the full Session engine are outside this comparison.

Per-round measurements are in [key37-2026-11-25.csv](key37-2026-11-25.csv).

## Reproduce

Initialize the pinned submodules and install the Rust `armv7-unknown-linux-gnueabihf` target. Build the harness on Windows using the same ARM Zig driver as Session.

```powershell
./audio/bench/Build-Key37.ps1 -Zig zig
```

Copy `.build/audio-graph-bench` to a temporary directory on the Key 37. Make it executable and run it three times to collect CSV output. The harness runs as a separate process and exercises the plugin's processing code without installing a plugin or opening a project.
