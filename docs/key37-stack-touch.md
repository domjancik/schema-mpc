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

The next hardware check is a two-column by three-row viewport. It needs to show the same stack before and after inserting at a seam, including a wide parent, correct hit targets over the full parent span, and a property edit on a physical Q-Link.

## Instrument pad spike

An instrument can receive MPC pad notes through the track. Effects receive no MIDI, and the MPC host discards VST MIDI output. The current SDK contract therefore covers pad input but gives us no route for lighting the physical pad LEDs from VST MIDI output. See the [SDK MIDI contract](../sdk/docs/host-contract.md#Midi).

Use a silent instrument on a dedicated control track as the first experiment. Route pad input to the active Schéma Master over local IPC. Assign the same pads to visible grid cells in selection mode and catalog entries in Add mode. Confirm note routing and whether it still works when the Master editor or another track has focus. Verify external or native pad LED feedback separately before depending on it. The Master continues to own the project graph and output.
