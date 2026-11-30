# Key 37 Session memory check

November 30, 2026. The MPC showed Low Memory while loading SchemademoT. The project stayed open and MPC PID 22864 stayed up throughout the cleanup. No patch, output or project settings were changed.

## RAM recovered

Two inactive test directories from earlier Schéma profiling occupied 309,680 KiB on the RAM-backed /tmp filesystem. I verified neither was in use, then moved both to the SD card under .schema-tools/profile-archive-2026-11-30. The live MCP service stayed in place.

| Counter | Before, KiB | After, KiB |
| --- | ---: | ---: |
| MemAvailable | 91,980 | 399,424 |
| /tmp used | 321,292 | 11,612 |
| Shmem | 347,040 | 37,460 |

A follow-up read showed 402,864 KiB available. The MPC host still used 1,473,537 KiB PSS for the open project. That process total includes native MPC allocations and cannot be attributed to one plug-in.

## Release comparison

Each version ran one output-disabled Master in the isolated ARM VST host on the same Key 37. Socket and lock names were isolated from the project. Values show whole-process PSS and include the small harness. Each condition sampled 3.5 seconds.

| Session | Idle PSS, KiB | Playing PSS, KiB |
| --- | ---: | ---: |
| 0.1.66 | 10,010 | 10,014 |
| 0.1.67 | 10,006 | 10,010 |
| 0.1.73 | 10,077 | 10,077 |
| 0.1.76 | 9,978 | 9,982 |

The 241 skin PNGs were byte-identical across these releases. All images would total 345.8 MiB if each decoded to RGBA once. That estimate includes 202.7 MiB of Compact stud strips. Native skin construction and cache retention were outside the isolated test. The [native editor follow-up](2026-11-30-key37-native-session-memory.md) measures first and repeated opens in the MPC app.

Keep large extracted profiling binaries on the SD card. Use only small active helpers in /tmp and remove or archive them when the run is over.
