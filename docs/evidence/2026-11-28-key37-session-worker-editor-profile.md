# Key 37 Session worker and editor profile

Measured November 28, 2026 on the Gen 1 Key 37. The ARM harness ran Session in a separate VST host on the hardware, with isolated socket and output ownership names. The Akai Remote Screen Viewer was closed during the run.

## Worker ownership

| One Master and eight Taps | Previous runtime | Session 0.1.73 |
| --- | ---: | ---: |
| Threads including host | 28 | 12 |
| Idle voluntary context switches per second | 473 | 313 |
| Playing voluntary context switches per second | 816 | 658 |
| Idle CPU, percent of one core | 2.42 | 1.63 |
| Playing CPU, percent of one core | 5.33 | 3.80 |
| Tap packets per 3.5 seconds of playback | 825 | 826 |

The table summarizes three 3.5-second samples for each condition. CPU covers the complete harness and is sensitive to device state. Thread count directly attributes two retired workers to each Tap. Source identity was checked in each live Tap packet run. The isolated lifecycle check also verified Tap, Master, then Tap again at 2, 4, and 2 threads including the test host.

## Detail view

The isolated editor harness sent 40 Q3 value changes at 61 ms intervals while processing 128-sample stereo audio at 44.1 kHz. The old and new code both committed all 40 changes and passed the sample-identical audio pass-through check.

| Value sweep | Previous runtime | Session 0.1.73 |
| --- | ---: | ---: |
| Host parameter notifications | 293 | 264 |
| Median time to displayed value | 23.14 ms | 20.45 ms |
| p95 time to displayed value | 35.57 ms | 35.78 ms |

A value edit now publishes the selected Detail card's changed labels from the cached layout. The visible value still waits for the 33 ms control tick. Neither this harness nor the MCP capture measures physical audio crackle or native Q-Link-to-screen latency.

## Native MCP

A temporary [mpc-addin-remote standalone server](https://github.com/jacob-sabella/mpc-addin-remote) at commit 77480c6f59c55f2db9862ea826865531f5389a64 listened on device loopback and was reached via SSH forwarding. The running 0.1.72 native Stack changed its selected property after all 18 MCP taps. There were zero established Akai Viewer connections. The captured round trip had a median of 926 ms, including SSH, touch, and full PNG capture and transfer. Use on-demand captures for visual evidence and local timing for editor latency.

![Native Session Stack captured via MCP](2026-11-28-key37-session-0.1.72-mcp-stack.png)

Session 0.1.73 was installed from the checksum-verified build. After restarting the app, the process loaded the new binary from the SD card and reopened the saved project. The same fixture and Dim block passed all 18 property-selection taps over MCP with no established Viewer connection. The median round trip including a full PNG was 1.56 seconds, and the process CPU sampler returned unusable zero deltas. Use the isolated VST timing above for the value-edit comparison. The next test is to wake the existing control worker immediately for pending Q-Link edits while retaining the periodic lighting and meter deadlines. Compare the committed-value tail and measure native redraw separately with one-shot capture.

![Native 0.1.73 Stack captured via MCP after restart](2026-11-28-key37-session-0.1.73-mcp-stack.png)
