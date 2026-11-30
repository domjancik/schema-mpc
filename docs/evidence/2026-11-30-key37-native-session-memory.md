# Native Session editor memory on the Key 37

November 30, 2026. MPC Key 37 Gen 1, firmware 3.10.1.12. Each run started a clean MPC app process and loaded the same offline XPJ copy with one Schéma Session Master insert. Playback was stopped. The A/B used the installed 0.1.76 ARM binary, the same Q-Link map, and byte-identical PNG artwork. Only the Stack skin definition changed. The current-skin run used the bundled 0.1.76 definition. One Remote Screen Viewer connection was active under every condition. Touch input and screen checks used the MPC directly.

The probe verified the Effects mixer before opening, then measured touch-down to the first visible editor frame. The memory sample came 2.5 seconds after that frame. Five reopen cycles followed the first open, with the editor closed back to Effects in between.

| Skin | PSS before editor | PSS after first open | PSS after fifth reopen | PSS after final close | First open | Median reopen |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 0.1.66, before optimization | 1,453.9 MiB | 1,453.9 MiB | 1,453.9 MiB | 1,453.9 MiB | 2.910 s | 2.978 s |
| 0.1.67, optimized | 1,447.9 MiB | 1,451.4 MiB | 1,451.3 MiB | 1,451.4 MiB | 1.364 s | 1.116 s |
| 0.1.76, current | 1,420.1 MiB | 1,433.7 MiB | 1,436.2 MiB | 1,436.2 MiB | 1.381 s | 1.198 s |

PSS is proportional resident memory for the whole MPC host. The optimized skin cut first-open time by 53% and median reopen time by 63%. Its final PSS was 2.6 MiB below the old skin. The current editor retained 13.7 MiB after its first open and another 2.5 MiB after its first reopen. From there through the final close the host stayed within 6 KiB of the first-reopen PSS. The sample covers settled allocations during the first six opens and can miss short-lived peaks.

The matching zero-Session control used 1,082.9 MiB PSS and had 738.5 MiB available. The current skin with one Session used 337.1 MiB more PSS before opening the editor and 353.3 MiB more after the final close. Both projects kept the same tracks and other plug-ins. This single cold-start control estimates the cost of one Session inside MPC, including host allocations triggered by the insert. The isolated VST worker measured about 10 MiB. The PNG set would occupy about 346 MiB if fully decoded once, which makes the native skin cache a plausible source of the difference. The measurement does not identify or attribute individual allocations.

The raw traces record PID, PSS, RSS, private dirty memory, swap, available system memory, shared memory, viewer connections, and timing. The timing columns in order are screen, leaving the source, header ready, body ready, press to editor, main-thread CPU, process CPU, bytes passed through read system calls, and physical storage bytes. Timing and CPU are in milliseconds, memory in KiB. The files and helper binaries on the MPC are under `[MPC-KEYS-37]/.schema-tools/editor-memory-2026-11-30`. RAM-backed `/tmp` usage stayed at 11,612 KiB in all samples.

[Before optimization trace](2026-11-30-key37-session-memory-66.json) · [Optimized trace](2026-11-30-key37-session-memory-67.json) · [Current skin trace](2026-11-30-key37-session-memory-current.json) · [Zero-Session control](2026-11-30-key37-session-memory-zero.json) · [Prior cleanup and isolated plug-in baseline](2026-11-30-key37-session-memory.md)

## Fixture selection on Session 0.1.77

On the Key 37, I selected Source dimmer by swiping the **Fixture** ruler in Copycat and in its Fixture Reference input. The Patch graph preview then showed intensity 102 on both the source and follower channels, 001 and 002. The physical DMX output stayed inactive during the test. Separate worker regressions cover the direct and child-reference routes independently and verify that stable IDs survive a project-state reload.

[Copycat ruler](2026-11-30-key37-copycat-fixture-ruler.png) · [Fixture Reference ruler](2026-11-30-key37-fixture-reference-ruler.png) · [Two-channel DMX preview](2026-11-30-key37-copycat-dmx-preview.png)
