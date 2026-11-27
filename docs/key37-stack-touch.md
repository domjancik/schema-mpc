# Key 37 stack touch test

On November 23, 2026, the Gen 1 Key 37 loaded Schéma Session 0.1.6 from the SD card after a full reboot. The test used a separate `Projects/schemastackspike.xpj` copy, with lighting output off.

1. Opened **Stack** on the Master and tapped Peak Power in row four. The selection marker moved and the inspector showed **Slot 2**.
2. Tapped **Wrap Clamp**. Clamp appeared in row four and the inspector switched to **Maximum 1.0**. Peak Power moved to row five.
3. Tapped Peak Power in its new row. The marker followed and the inspector again showed **Slot 2**.
4. Tapped **Next rows**. The remaining two nodes appeared in the first two slots on page two. **Previous rows** returned to page one.

Screenshots came from the MPC Remote Screen Viewer's screenshot button. [Initial stack](evidence/06-stack-before.png) · [Reselected block after wrapping](evidence/07-stack-after.png) · [Second page](evidence/08-stack-page-two.png)

The prototype uses fixed touch slots. Unused slots keep their backgrounds, unbound static headings failed to render, and the status displayed a raw zero. The physical Q-Link knobs were not exercised. The prototype confirms that a graph edit, its touch targets and their inspector contents can update without leaving the tab.

## Dark grid design

[Wireframe generated for design review](key37-dark-grid-wireframe.png)

Schéma Rework identified the current style source as `domjancik/schema-rs` at `366084c3b27be4d4494241a0f3cfde7bb749165c`. Use `web/stack-layout.js` for geometry and `web/stack-editor.css`, `web/interface.css` and `web/style.css` for card chrome and dark colors. Keep the top studs and bottom recess of the touching shells, the parent span across its input columns, the category palette, and the mint selection outline. Keep the selected block's properties and physical Q-Link assignments visible next to the grid.

Q1 moves block selection. The selected outline is its feedback. Start property assignments at Q2. The wireframe predates this mapping. The 0.1.7 stack probe maps the first knob in the active bank to Block, the second to Property and the third to New value.

## Native grid on hardware

The 0.1.9 **Stack** tab uses a two-column, three-row view into the graph. It follows the selection through deeper or wider stacks. Graph cards use the dark category colors and interlocking edges. Q1 selects a block, Q2 and Q3 adjust the selected Clamp directly, and Q4 is Bypass.

The MPC opened `mpcgridcheck.xpj`, built by replacing the graph in an offline project copy and carrying its project data alongside it. Clamp opened selected with Minimum 0.10 and Maximum 0.75. In the native editor, tapping the far right of the wide **Add** card selected the parent. A touch edit changed Clamp Maximum to 0.52 and held after reselecting it. Tapping the round seam button opened **Insert below**, paging the catalog exposed **Invert**, and choosing it rebuilt the grid at the correct seam. **Add input** added a second Constant and followed it into the next column.

[Native dark grid](evidence/11-native-dark-grid.png) · [Block picker](evidence/12-native-grid-picker.png) · [Invert at the seam](evidence/13-native-grid-insert.png)

The fixed viewport crops wider branches and the direct inspector supports Clamp and Bypass. Other properties are available on **Props**. The physical knobs and on-card live output readouts remain separate acceptance checks.

## Live feedback and editing

Schéma Session 0.1.11 shows evaluated output on visible Stack cards. Scalar meters use a dimmer-scale response that expands quiet signals, with a minimum tick for positive values. Color-only cards show an approximate swatch. Rotation-only cards show the dominant axis angle as a small dial. **Live off** hides the readouts and leaves the USB-DMX routing and playback controls available.

Q1 selects the block, Q2 selects its property, Q3 edits the value, and Q4 picks the insertion position for **Add input**. The Stack's touch controls support the same selection and editing flow. Numeric, boolean and option values are editable here. Text, vectors, colors and driver-wired properties remain in Studio.

On a four-knob Key 37, Session 0.1.72 uses the first physical column (slots 13, 9, 5, 1) for those four controls in Stack Screen mode and in its Program defaults. The Pocket subtab declares its bank direction explicitly. The former sequential Program defaults explain the reported fixture control on page 3, Q3 and block control on page 4, Q3. The fixed map leaves those later columns unassigned. The isolated Key 37 host verified all four parameter handlers immediately after Pocket Author edits. [Native Stack after reopening](evidence/2026-11-27-key37-session-0.1.72-qlink-focus.png)

### Pocket cursor insertions

The vvvv cursor moves over integer grid cells, including distinct cells inside a wide parent. In structural edit mode, Up dispatches `SelectAndLiftAction`, Left and Right dispatch `SelectAndInsertAction`, and Enter exchanges the hovered block. Down has no structural action in that version. See the original `Main/vl/UI/Cursor/Schema.UI.Cursor.vl`, source revision `f0ff60d`.

Session 0.1.71 resolves the owner's input from its visible column span. **Edit + Up** lifts that input by wrapping the whole branch in a new block. The picker names the input and marks its connector. For a leaf, this adds the first input. **Edit + Down** is the MPC shortcut to wrap the hovered block itself, placing the new block below it. Pocket Left and Right retain their existing sibling insertion shortcuts.

**Delete block** asks for confirmation and retains the selected block's inputs. **Move branch** marks the source. Select a new parent and tap **Paste as input** to append that subtree, or cancel. The worker rejects cycles and preserves the IDs of the moved block and its descendants.

On the Key 37, Timed's Speed changed from 0.50 to 0.84 with a touch drag and returned to 0.50. The delete prompt and the branch move mode were exercised and cancelled on the performance copy. Automated worker tests cover the graph mutation and reject invalid branch destinations. Physical Q-Link turns still need an on-unit check.

The final build visibly showed the quiet Peak Power and Clamp signal and Timed's rotation dial. During playback the MPC sent 302 channel 1 frames in ten seconds, 19 with nonzero output.

[Live audio Stack](evidence/21-native-live-stack.png) · [Timed rotation](evidence/20-native-rotation.png) · [Delete confirmation](evidence/17-native-delete-confirm.png) · [Branch move mode](evidence/18-native-move-branch.png) · [Live feedback off](evidence/19-native-feedback-off.png)

## Three-column Stack and categorized picker

Schéma Session 0.1.14 shows three columns with the property inspector alongside. Edge chevrons appear when the graph continues in that direction. Tap one to select the nearest hidden block and bring that section into view. Previous block, Next block and Q1 still step through the Stack.

The add and insert pickers use Create, Modify, Combine and Other. Each category has a generated icon and a selected state. Entries use the canonical catalog title and show their behavior path underneath, such as Create / Value / Audio. Add input starts in Create and Insert below starts in Modify. Every catalog entry remains reachable.

Q2 shows a numbered position and one tick per editable property. It follows the selected block as its property count changes. Q3 still edits the active property.

The Key 37 recording shows three adjacent blocks, Timed advancing from its first to its third property, the left chevron bringing the LFO branch into view, and the picker changing from Create through Modify to Combine. The demo used an older wide graph. Playback was restored afterward on the new `Projects/schemaaudioliveTT.xpj` copy with the saved 1.15-second LFO and USB-DMX route.

[32-second Key 37 video](evidence/22-key37-stack-navigation.mp4) · [Property ticks](evidence/23-key37-property-ticks.png) · [Categorized picker](evidence/24-key37-categorized-picker.png)

Use the Remote Screen Viewer's camera for checkpoints and its Record control for short clips that show navigation, feedback or editing. Keep the clip on the relevant MPC screen and stop recording once the interaction is visible.

## Property timeline

Schéma Session 0.1.15 keeps every editable property stop visible in the Q2 timeline. Alternating border colors separate the stops and the mint playhead marks the active one. Drag horizontally across the timeline or turn Q2 to move the playhead. The property name and Q3 value update together. A Key 37 touch test scrubbed from Period (1.15 seconds) to Type (Sine) and back.

[11-second scrub demo](evidence/25-key37-property-timeline.mp4) · [Timeline screenshot](evidence/26-key37-property-timeline.png)

## Bounded Q-Links, exchange, and clock

Q1, Q2 and Q4 treat a fast turn as a direction. The editor drops movement during the repeat interval and clamps the selection before publishing it. Q2 uses a 260 ms interval. Its timeline puts ticks on the zone borders and centers the property names in their zones. Drag across the timeline to select a property. Q3 adjusts the selected value.

**Exchange** replaces the selected block in place. Its ID, inputs, bypass and compatible properties and drivers carry over. **Modify → Gain** multiplies the incoming scalar. **Create → Clock** returns the MPC transport phase over the selected number of beats. The clock-capable **Create → LFO** interprets Period in seconds with Sync Off and in quarter-note beats with Sync On. Existing LFOs remain seconds-based and can be exchanged for the clock-capable LFO.

Double-tap the property value to open Schéma's decimal keypad or the choice list for On/Off and LFO waveforms. The firmware's own keypad opened but rejected decimal entry through the VST parameter interface. Schéma's touchscreen keypad applies the entered decimal or whole number in the property's units. The skin accepts the host's Enter action, but Return from the Remote Screen Viewer did not trigger it.

On the Key 37, a test copy accepted 0.86 seconds, kept the value through Exchange, then changed the unit to beats with Sync on at 120 BPM. Gain inserted at unity. The final 0.1.20 build displayed centered property titles and kept all four fast keypad taps in order. The original graph was restored from `Projects/schemaaudioliveTTT.xpj` with Audio 001 monitoring input 1/2 and USB-DMX playback. The channel 1 relay reported 301 nonzero frames in 10 seconds.

[Centered property zones](evidence/28-key37-labeled-property-zones.png) · [Keypad and waveform video](evidence/29-key37-property-entry.mp4) · [Exchange and Sync video](evidence/27-key37-clock-exchange.mp4)

## Parameter values on cards

Schéma Session 0.1.21 shows up to three editable parameter values on the right side of each Stack card. The values update when the block is edited on the MPC or in Studio. Blocks without editable parameters leave that space clear.

Q2's playhead glides between property zones while retaining the 260 ms repeat interval. The playhead follows horizontal touch drags and settles at the center of the selected zone. Q3 uses the same labeled zones and border ticks for switches and enum values. Continuous parameters use a full-width value bar. Double-tap the displayed value for exact numeric entry.

On the Key 37, moving from Crossfade's Fader to Shape showed two intermediate Q2 playhead positions in the recording. Dragging the Q3 timeline switched Shape from Linear to Sine and immediately updated the card readout. The test returned Shape to Linear. With the saved project playing, the USB-DMX relay sent 301 channel 1 frames in 10 seconds, including 156 nonzero frames.

[Card values and LFO choices](evidence/30-key37-card-values.png) · [Crossfade Shape](evidence/31-key37-crossfade-shape.png) · [Hardware recording](evidence/32-key37-value-timeline.mp4)

## Grid-aligned connectors

Schéma Session 0.1.22 places each input stud directly under its child block's output notch. Odd-width branches use a column center and even-width branches use the midpoint between columns. Panning keeps these positions anchored to the full graph. A connector outside the viewport is hidden until it comes into view. The insert button follows the selected block's output notch.

[Aligned joints on the Key 37](evidence/36-key37-aligned-joints.png)

## Continuous Q2 position

Schéma Session 0.1.23 binds Q2 and touch scrubbing to the same continuous position across the property ruler. The playhead follows that position within each zone and stays where you leave it. A zone boundary changes the active Q3 property. Selecting a different block or pressing Next property positions the playhead at the chosen zone's center.

## Macro automation

Schéma Session 0.1.24 exposes eight fixed, continuous automation lanes on the Master insert. The MPC caches the VST lane definitions when it loads the plugin. The Stack's Q3 edit control changes meaning with the selection, so it is unsuitable as the identity of an automation lane.

Open **Macros** to drag the eight values or use Q-Links in two banks of four. Open the same soft key again to reach the legacy Props subtab. To use a lane in the graph, add **Create → Macro** and choose **Lane**. Multiple blocks can read the same lane. The Macros remain independent of the currently selected block and follow the MPC's recorded values in Read mode.

On the Key 37, the Audio 001 insert was set to Write in `schemamacrocheck.xpj`. Two moves were recorded on each of Macro 1 and Macro 2. Both faders moved independently in Read. The saved XPJ had three events per lane, including its initial point. The test Macro source read Macro 1. The VST state check separately verified that all eight values survive a state round trip.

[Macro faders](evidence/33-key37-macros.png) · [Macro source](evidence/34-key37-macro-source.png) · [Write and Read recording](evidence/35-key37-macro-automation.mp4)

## Instrument pad spike

An instrument can receive MPC pad notes through the track. Effects receive no MIDI, and the MPC host discards VST MIDI output. The current SDK contract therefore covers pad input but gives us no route for lighting the physical pad LEDs from VST MIDI output. See the [SDK MIDI contract](../sdk/docs/host-contract.md#Midi).

Use a silent instrument on a dedicated control track as the first experiment. Route pad input to the active Schéma Master over local IPC. Assign the same pads to visible grid cells in selection mode and catalog entries in Add mode. Confirm note routing and whether it still works when the Master editor or another track has focus. Verify external or native pad LED feedback separately before depending on it. The Master continues to own the project graph and output.

The instrument should also expose ordinary routed MIDI as graph sources. Preserve the channel and note or controller number when forwarding messages to the Master. Start with note gate, velocity, CC, pitch bend and aftertouch so played or sequenced MIDI can drive a graph independently of the pad shortcuts.

## Fixture patch and Art-Net destination

Schéma Session 0.1.26 exposes the fixture model, pixel count, DMX start address, and Art-Net destination on **Patch**. A fixture edit is applied as a group. Save the project to retain it and the destination. **Use SD IP** restores the package default. The Studio **Output** model editor provides custom channel layouts.

The Key 37 test set Fixture A to RGB, 12 pixels, starting at DMX 091. With the test arrangement playing, the PC received 20 full ArtDMX frames at 192.168.1.106:6454, port-address 31001. DMX 091–126 carried levels of 0 and 69 during capture. The saved test project, schemapatchcheck.xpj, contains the 12-pixel RGB patch and explicit IP in the Master state. Overlap rejection and migration from older project state were verified in the worker tests.

[Patch screenshot](evidence/36-key37-fixture-patch.png) · [11-second Patch demo](evidence/37-key37-fixture-patch.mp4)

## Audio-driven MIDI feasibility

The Key 37 on MPC 3.10.1.12 discards VST MIDI output. Use the Linux ALSA sequencer from a Schéma worker or a short-lived helper. Keep ALSA calls outside the audio callback. [inMusic SDK host contract](https://github.com/inmusic-software/mpc-plugin-builder-sdk/blob/main/docs/host-contract.md#midi)

Two temporary probes ran over SSH while the current project stayed open:

- A native ARM process sent channel 16 CC 102 with values 17, 72, and 0 via each USB MIDI gadget port. A Windows WinMM listener received the exact sequence on each corresponding input. ALSA f_midi port 0 reached Windows MPC Key 37 MIDI, and port 1 reached MIDIIN2 (MPC Key 37 MIDI). This tested the USB path with fixed values.
- A read-only ALSA source called Schema USB test / CC probe advertised for 12 seconds without sending any events. The running MPC 3 process opened a subscription to that source. The source disappeared when the probe exited. This tested discovery. The MIDI round trip below verifies MIDI Learn and project recall.

The Key 37 also exposed its physical DIN MIDI Port A and the attached MiniLab 3 over ALSA. A Schéma worker can select these endpoints by name at runtime. An external DIN receiver is still needed for an end-to-end cable test. [ALSA sequencer reference](https://www.alsa-project.org/alsa-doc/alsa-lib/seq.html) · [Akai MIDI port reference](https://support.akaipro.com/en/support/solutions/articles/69000873948-akai-pro-mpc-series-understanding-the-midi-ports-on-your-mpc)

Start with Audio 001 or any Schéma tap feeding Peak or RMS, a Gain or Clamp block, then one MIDI CC output lane. Expose destination, channel, CC number, smoothing and range. Send only changed values at a bounded cadence, starting at 30 Hz. Route that lane to a named Schéma MIDI input on the MPC and use Control in MIDI/Sync to learn a target instrument or insert parameter. Test the same lane on USB and then DIN. Run the initial probe in a helper and put the sender in the Master worker if the routing and reconnect behavior hold, so regular use can start from the plug-in. Keep each lane outbound by default to avoid controller feedback loops. [Akai MIDI Learn guide](https://support.akaipro.com/en/support/solutions/articles/69000858700-mpc-series-mapping-plugin-parameters-in-mpc-standalone-and-mpc-2-0-mpc-beats)

For notes, first test onset or a threshold with hysteresis, mapping level to velocity and scheduling explicit note-offs. Deriving note pitch from audio requires separate pitch detection. Test record and replay of the mapped control independently of live modulation.

### MIDI track round trip on Key 37

On firmware 3.10.1.12, the Schéma ALSA probe exposed two MIDI ports. The MPC connected to both without installing a VST.

- **MIDI 001** played the test arrangement to **Schema MIDI Spike From MPC**, channel 1, with input monitoring Off.
- The probe transposed notes up 12 semitones, sent them on channel 2, and sent CC 74 with the note-on velocity. The trace recorded 48 → 60, 52 → 64, and 55 → 67.
- **Plugin 001-1 / Hype** monitored **Schema MIDI Spike To MPC**, channel 2, with input monitoring In. Enable **Control** on this port in MIDI/Sync to learn CC 74 to Hype Cutoff. Track is also enabled, with Global off.
- The MPC saved and reopened `schemamidiverified.xpj` in the SD Projects folder. Replay generated CC 74 values 38, 102, and 74. Hype displayed 58% cutoff for the final value 74. This test kept the same live ALSA ports across reload.
- The chord was scheduled to hold for 6.30 seconds. Physical STOP released notes 60 and 67 together after 2.180 seconds. An independent SSH run with MMC Stop released both after 1.355 seconds. Both traces ended with zero held notes. The MPC sent ordinary note-offs to the probe when it stopped.

The Linux MIDI devices expose the keyboard's hardware endpoints, attached controllers, the USB gadget, and virtual ports. The live ALSA client and port inventory showed no endpoints named for project tracks. The SDK provides MIDI for an instrument's own host-routed track. Physical MIDI sources can be subscribed to directly. To export sequenced notes from an MPC track, the tested path is a native MIDI track routed to a named Schéma port. The test establishes what is accessible through the public host interface and the OS MIDI endpoints, with custom application internals outside its coverage.

The [probe source](../multi/midi_roundtrip_probe.c) builds as a standalone ARM32 Linux binary with Zig. Start the binary without arguments to publish the two ALSA ports, or pass `--self-test` to validate the mapping. The probe is temporary and uses no network listener. It must be running when opening the saved test project. Restarting the probe can change ALSA client IDs, and rebinding across a cold boot has not been tested.

For remote transport, enable **Receive MMC** in MIDI/Sync if needed. Find the current port named **Schema MIDI Spike To MPC** under client **MPC 3** in `/proc/asound/seq/clients`. Run the same binary over SSH with `--mmc CLIENT PORT play-start` or `--mmc CLIENT PORT stop`. The tested address was `129:18`. [Akai transport reference](https://support.akaipro.com/en/support/solutions/articles/69000868287/)
