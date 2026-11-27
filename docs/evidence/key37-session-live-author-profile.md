# Key 37 Session Pocket authoring during playback

An isolated VST2 test host ran the ARM plugin on the Key 37 alongside the MPC app. It used a separate Pocket socket and an in-memory default project with one block inserted by the test. It sent eight alternating pad moves between the parent and its input. The host counted VST parameter notifications and display update requests. It also scheduled a 128-frame stereo audio callback every 2.902 ms. The test audio stayed inside the isolated process.

| Build | Reported transport | Parameter notifications | Display update requests | Audio callback median / p95 / max |
|---|---|---:|---:|---:|
| 0.1.67 | Stopped | 1,128 | 16 | 10.21 / 23.33 / 55.12 µs |
| 0.1.68 | Stopped | 656 | 8 | 10.21 / 21.87 / 42.58 µs |
| 0.1.68 | Playing | 660 | 8 | 9.92 / 21.00 / 51.04 µs |

Each run includes 560 audio callbacks spanning authoring and navigation. The baseline exited Author when playback started. The update stayed in Author, entered it again during playback, added a Constant, changed its value, exchanged it for Add, and deleted it. Audio output matched the input samples exactly. The isolated host excludes the MPC graphics host, audio hardware, and USB-DMX. These measurements establish a reduction in display work and do not establish the source of audible crackles in the MPC app.
