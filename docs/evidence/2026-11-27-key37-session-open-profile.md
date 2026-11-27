# Key 37 Session editor open profile

Tests ran on the Gen 1 Key 37 with MPC firmware 3.10.1.12 and the same saved project, with transport stopped. The device timed from touch-down to the first matching editor frame using the local KMS display. The test held each touch for 65 ms and sampled the display every 16 ms. CPU time came from the MPC main thread's process counters. The first sample follows an app restart. Later samples reopen the same loaded instance without restarting. The filesystem cache was not flushed between conditions.

The nine diagnostic comparisons use the same Session 0.1.65 ARM binary. Experimental skins were mounted transiently. The original skin was tested at both ends of the first pass.

| Skin | First Master open | Warm Master median | Warm main-thread CPU median |
|---|---:|---:|---:|
| Production 0.1.65, baseline repeated | 4.18 s | 3.21 s | 2.84 s |
| Compact stud artwork stubbed | 3.76 s | 3.18 s | 2.81 s |
| All three Stack zooms' artwork stubbed | 4.09 s | 3.26 s | 2.87 s |
| Only exact component definitions deduplicated | 4.17 s | 3.22 s | 2.86 s |
| Stack controls removed | 0.66 s | 0.58 s | 0.41 s |
| Session front-page controls only | 0.20 s | 0.21 s | 0.16 s |
| Timeline labels limited to 12 zones | 1.43 s | 1.29 s | 1.10 s |
| Same timeline labels grouped by layout | 1.43 s | 1.34 s | 1.16 s |
| Timeline labels removed | 1.41 s | 1.08 s | 0.94 s |
| Production 0.1.67 | 1.55 s | 1.40 s | 1.13 s |

The baseline has two first opens and six warm opens. Every other row has one first open and three warm opens. Tap 2 warm opens were 3.16 s median with the baseline and 1.30 s on 0.1.67. Some test conditions had one Tap 2 sample after Master; see the CSVs. The process reported zero physical bytes read during the timed intervals.

The artwork experiment keeps widget construction intact and replaces images with valid, much smaller PNGs. The grouped-label experiment preserves label content and counts while moving the common visibility condition to a parent element per layout. These comparisons point to native control construction and visibility binding as the main source of the warm-open delay. Individual host function costs remain unmeasured. The decoded artwork size is an estimate that assumes every image is expanded to RGBA.

0.1.67 uses one enum ruler in the direct-edit states and groups both rulers' labels by count. The Stack has 1,021 top-level controls versus 2,543, and the labeled layouts still cover all 32 counts. The production build leaves the card assets unchanged.

- [Skin matrix](2026-11-27-key37-session-skin-profile.csv)
- [Timeline variants](2026-11-27-key37-session-timeline-profile.csv)
- [Installed-build timings](2026-11-27-key37-session-optimized-open-timing.csv)


On-device captures showed pixel-identical property and LFO choice ruler regions before and after the change. A touch drag from Type to Period and back also restored the original selection. The hardware capture evidence is the [property ruler](2026-11-27-key37-session-0.1.67-grouped-property-timeline.png) and the [LFO choice ruler](2026-11-27-key37-session-0.1.67-grouped-enum-timeline.png).
