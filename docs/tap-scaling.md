# Eight-tap measurement on Key 37

The ARM VST ran on the physical Gen 1 Key 37 under firmware 3.10.1.12 in a deterministic VST host. Each run processed stereo buffers of 128 samples at 44.1 kHz for 10 seconds. The harness fed a known level to each tap in turn. A Windows receiver checked the resulting Art-Net level for every tap. Studio was exercised with a pairing-page request in the final run.

| Taps | Studio | Process CPU, % of one core | RSS above loaded VST, MiB | Art-Net frames in sample | Median gap | Largest gap |
| ---: | :--- | ---: | ---: | ---: | ---: | ---: |
| 0 | Off | 1.28 | 7.65 | 290 | 33.18 ms | 63.42 ms |
| 1 | Off | 1.53 | 7.68 | 290 | 32.89 ms | 106.71 ms |
| 2 | Off | 1.83 | 7.78 | 290 | 33.18 ms | 58.60 ms |
| 4 | Off | 2.31 | 8.21 | 290 | 32.72 ms | 160.41 ms |
| 8 | Off | 3.30 | 9.06 | 289 | 32.87 ms | 89.93 ms |
| 8 | On | 5.84 | 12.03 | 290 | 33.10 ms | 79.54 ms |

All eight tap levels matched. Studio served the first pairing page in about 212 ms in this run. The CPU sample includes startup and an idle server with one HTTP request. Packet gaps use timestamps from the LAN receiver. This measures the VST path and one simple lighting output while the regular MPC app is idle. A full mixer project with eight source tracks, dense graphs, or continuous browser editing can use more resources.

## Repeat the measurement

Build the Key 37 SD package, then build the harness with the same Zig target from the repository root.

```powershell
zig c++ -target arm-linux-gnueabihf.2.31 -mcpu=cortex_a17 -std=c++17 -O2 -Isdk/framework multi/session_harness.cpp -ldl -o .build/session-harness
python multi/measure_taps.py MPC_IPV4 RECEIVER_IPV4 --known-hosts SSH_KNOWN_HOSTS --output .build/key37-taps.json
```

The Key 37 must accept SSH with a known host key. Disarm the Master and close Studio before launching the benchmark so the harness owns the meter socket and Studio port.
