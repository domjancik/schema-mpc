# Key 37 Session editing and lighting cadence

Both ARM builds ran on the same Key 37 in an isolated VST host alongside the MPC app, with 128-sample stereo processing and playback reported active. The test used a separate Pocket socket, meter bus, and lighting ownership file. It sent 20 alternating moves between a parent and child. Pad timing ends when the VST block parameter changes. The test does not time the MPC repaint.

| Measurement | Session 0.1.68 | Session 0.1.69 |
|---|---:|---:|
| Parameter notifications for 20 block moves | 1,595 | 856 |
| Display requests for 20 block moves | 20 | 20 |
| Pad to selection median / p95 / max | 19.32 / 19.66 / 19.75 ms | 1.12 / 1.16 / 1.91 ms |
| Longest Art-Net gap during a forced 180 ms editor stall | 214.42 ms | 34.32 ms |
| Stereo callback median / p95 / max | 9.62 / 20.41 / 279.40 µs | 9.62 / 19.83 / 266.86 µs |

The loopback tests received 10 and 18 packets respectively in the same 600 ms sampling window. Every sampled packet retained channel 1 at DMX level 128. The audio buffers matched their inputs exactly. Live add, parameter changes, exchange, and delete passed.

0.1.69 obtains the active grid geometry, card labels and values, edge navigation, and input seam from a single layout. It computes the new snapshot before publishing label changes and suppresses unchanged card text updates. Pocket events can wake the editor between scheduled graph ticks. Art-Net and USB-DMX now use the same independent output worker and hold the latest valid frame for up to 500 ms. Explicit blackout still applies on the next output tick, and an owner change invalidates the previous output frame.

The regular MPC app loaded the checksum-verified 0.1.69 binary from the SD card and reopened `pocketrecorder1125Chill.xpj`. An injected Pocket Right press moved the native Author cursor from Gain to LFO and the inspector switched to Period, Sync, and Type. [Native Stack capture](2026-11-27-key37-session-0.1.69-pocket-right.png)

The isolated test includes neither physical USB-DMX nor the MPC audio device. An MPC audio recording under dense live edits is still needed to determine whether the original crackle persists.
