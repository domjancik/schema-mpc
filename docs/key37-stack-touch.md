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

The next hardware check is a two-column by three-row viewport. It needs to show the same stack before and after inserting at a seam, including a wide parent, correct hit targets over the full parent span, and a property edit on a physical Q-Link.
