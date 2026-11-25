# MIDI, macros, and Audio Stack exports on Key 37

These builds target Gen 1 Key 37 on MPC OS 3.10.1. Session and Audio Stack are separate plugins with the same native Stack and Macro controls. Session owns MIDI ports and lighting output. Audio Stack renders its graph in C++.

## Macros

Select a block and a continuous property in Stack, then select **Assign macro**. Choose one of eight host lanes, set the property values at **0%** and **100%**, and apply. The endpoints can run in either direction. The Macros page shows each lane, its current value, and the first assigned property with a count of additional assignments.

The selected property shows its driven value. **Clear** holds the current value as the manual setting. **Undo clear** restores the assignment. The lanes are local to each plugin instance. Session uses the range supported by the current Rust driver, between 0 and 1 within the property's bounds. Audio Stack uses the property's full continuous range. Existing advanced Session drivers remain editable in Studio.

Choose **Create → Macro** to use the lane as a signal inside either graph. An Audio Stack Macro block can also publish an export for a Session fixture so one lane can drive both graphs.

## Audio exports

Select an Audio Stack block and choose **Export 1** through **Export 8**. The assignment is saved with the block. **Export off** clears it. Claim each slot once per project across active Audio Stack instances. A second publisher on the same slot makes the export temporarily unavailable.

In Session, add **Audio Stack Peak** or **Audio Stack RMS** from the Audio subcategory and choose the matching export number. Set **Fallback** for an unavailable signal. An active export reporting zero is silence. Scope and Live feedback can stay off in Audio Stack. When Session's Art-Net or USB-DMX output is armed, playback opens the local export receiver. Studio can also open the receiver for preview with lighting output off.

On the hardware test, with Scope off, the oscillator's Art-Net channel reached 255 in both captures. Raising the Gain macro from 0 to 0.971 raised the second-channel median from 41 to 152 across frames with the oscillator channel at 255. The two signals came from different nodes of the same preset. The capture used the MPC's loopback address and universe 31001.

## MIDI

Turn on **MIDI I/O** in the Session Master. In MPC Track I/O, send a MIDI source track to **Schema MIDI Spike From MPC** and select **Schema MIDI Spike To MPC** as the receiving track's input. The MIDI page sets the filter channel, transpose, output channel, selected CC, target CC, and the two range endpoints. Route 1 also maps note velocity to the selected target CC. A configured input CC can drive that same destination. The second named input/output pair is enabled separately. Use the receiving track's normal output routing to reach an external MIDI device.

The **MIDI velocity** and **MIDI CC in** blocks expose a route's latest normalized input in the Session graph. **MIDI CC out** and **MIDI note gate** turn a value source into a controller or a threshold-driven note during playback. Both send through the first return port. CC sends are capped at 25 per second per target and suppress repeated values. Stop releases held notes from the MIDI routes and the note gate.

On the hardware test, the same saved project reconnected when an unrelated ALSA client occupied the old numeric ID. The trace captured transposed notes and velocity-to-CC on channel 2, plus audio-to-CC and threshold note output on channel 3. MMC Stop released the two held transposed notes and the generated note. Use separate MPC track routes when two tracks send the same channel. Tracks merged into one port and channel lose their original track identity.

## Pads

Turn **Pads** on in a Stack view while stopped. Send MIDI notes 36–51 to the Audio Stack instrument, or send them to **Schema MIDI Spike Route 2 From MPC** with Session MIDI I/O on. Session uses Route 2's input channel while pad editing is active.

The first pads select visible cards or catalog rows. The last four select categories where available. Session also accepts the preceding two pads for catalog paging. Starting Play or Record exits pad editing. The new project load clears the mode. Injected MIDI pad notes selected blocks on both plugins and exchanged a block in Session on the Key 37.

## Coverage still open

- Full native lane renaming and the complete target list. The Macros page shows a target summary. Exact range entry uses the mapping sliders.
- Hardware automation Write/Read on both plugins, including a sustained filter test and a single recorded lane shared across Audio and Session.
- A freely reorderable MIDI event graph. The MIDI page provides two configurable routes for the note event path. Scalar MIDI inputs and outputs are authored as Stack blocks.
- Direct DIN capture, explicit same-channel two-track isolation on hardware, and a physical pad-bank and LED test. The public VST output path is discarded by MPC, and ALSA exposes devices and virtual ports rather than individual firmware tracks.
- Real fixture response and event-to-packet latency for Audio Stack exports. The package passed Art-Net loopback and the physical light was outside this check.
- Sound in Remote Screen recordings. The Key 37 connection reported that the device did not offer audio.


## Audio callback timing

One on-device benchmark round used eight voices, 128-sample blocks at 48 kHz, and a 2.667 ms callback deadline. The 16-block graph measured 1.61 ms at p99 with ordinary rendering, 1.63 ms with one mapped macro, and 1.64 ms with two exports. The 4-block graph measured 0.56, 0.60, and 0.61 ms respectively. Each of those paths processed 2,400 timed callbacks and produced sample-identical audio. No callback in those cases missed the synthetic deadline. The benchmark does not include the MPC mixer or audio driver scheduling.
