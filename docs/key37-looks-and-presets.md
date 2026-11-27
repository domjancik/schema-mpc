# Stack presets, looks and fixture groups on Key 37

## What Schéma already has

The Rust project stores fixtures with stable IDs, positions, groups and DMX addressing. Stack layers live in a separate content map keyed by fixture ID. Desktop Studio already saves portable content presets as fixture/layer/stack entries. `ApplyContent` targets those entries, and Studio can publish content presets for Director cues. The desktop scene editor also has multi-fixture selection for layout tools.

The MPC Scene tab shows and arranges fixtures, Patch edits addressing and models, and Stack edits the active fixture. The Master’s state travels with the MPC project. Pocket navigation already has Stack and Fixtures modes. Its Parameters mode binds individual properties to pads, and the USB investigation verified live pad RGB without switching device presets.

Source paths include `deps/schema-rs/src/model.rs`, `deps/schema-rs/src/engine.rs`, `deps/schema-rs/src/library_api.rs`, `multi/README.md` and `multi/pad-pocket/map.h`.

## What to save

| Item | Saves | Recall |
| --- | --- | --- |
| Stack preset | One authored stack, its drivers and its input dependencies | Apply a copy to a specified layer on one fixture or a selection |
| Look | Named fixture/layer content plus explicitly selected fixture trims and optional Master macro values | Recall a lighting state in the active rig using saved target IDs |
| MPC project | Entire host project and Session state, including patch, models, looks, fixture groups and Pocket assignments | Use the MPC’s normal project load |

Name the new performance view **Looks**. Keep **Scene** for fixture placement and selection. Put a **Save as preset** action in Stack and **Capture look** in Looks. The capture sheet lists the affected fixtures and layers, with **Selected fixtures** and **All fixtures** as explicit choices. Look recall preserves fixture positions, patch addresses, pixel counts, models, output route and Output arm state. Save snapshots authored stacks and selected values. Live samples, tap readings and effect phases are runtime data.

Capture macro values only when explicitly selected. Show that Master macro changes can affect fixtures outside the look. Preserve the existing macro assignments and automation lanes. During host automation, leave macro recall unavailable for lanes the host is writing or playing back until reliable ownership can be verified. Add patch snapshots separately if that workflow is requested.

Pocket slots refer to a saved revision. From the Looks view, choose a slot and **Assign saved…** or **Capture current…**. An assigned Look already contains its targets. A Stack preset shortcut stores the destination fixture IDs, layer and input bindings chosen in its Apply preview. Capture creates a new revision first. Updating a slot explicitly moves it to that revision. Several slots can point to one saved item. Store content, slot assignments and referenced dependencies in the project for portable recall. Use Studio’s portable content format for external import/export, with an extension for look metadata and macro snapshots.

## Apply one stack or edit to several fixtures

Use one shared selection model in Scene, Stack and Patch: a single focused fixture supplies the inspector, and a set of checked fixtures supplies the destination. **Select multiple** enables tap-to-toggle on Scene markers or rows. A count and names appear in the toolbar. Saved fixture groups can refill the selection. Store group membership by fixture ID. The preview freezes the resolved IDs, including when targets came from a group.

```text
 Scene                                          3 selected
 [✓ Key dimmer]  [✓ Back pixels]  [✓ Wash]  [  Desk]
 [Front lights ▾]                              [Clear]

 Apply stack · Warm pulse
 Targets        Key dimmer, Back pixels, Wash
 Layer          [Layer 1 ▾]
 Tap source     [Keep each fixture's Tap ▾]
                2 replacements · 1 empty layer
                                      [Apply to 3]
```

**Apply stack** copies the authored graph into the explicit layer of each selected fixture. Each copy evaluates with that fixture’s geometry and model. Offer **Keep each fixture’s Tap** only when the source preset declares a named input role and each destination can resolve it. Otherwise show the source tap, macro or fixture reference and offer an explicit mapping. Validate model compatibility. Show a warning when a color effect applied to a dimmer would discard color, and allow it only if the user confirms the resulting behavior.

**Apply parameter to selected** is a separate action beside the edited property. Start with common fixture-level light controls such as trim. Extend to mapped stack parameters only where all targets have an unambiguous matching role and compatible property type. Show the new value and target count. Keep structural edits in the focused stack except when the user explicitly applies a preset. In Patch, a batch model or pixel-count edit needs a complete footprint preview. Any overlaps block the entire operation. Address changes need an explicit repatch operation.

Use copies for the first release. A later **Link stack** action can let a group share a graph while retaining per-fixture tap and offset overrides. The editor should show that the edit affects all linked fixtures and offer **Detach copy**.

## Pocket shortcut proposal

| Gesture | Result |
| --- | --- |
| Shift + PAD 12 | Open Looks. PAD 12 alone opens Fixtures |
| Tap an occupied slot | Recall its assigned Look or apply its assigned Stack preset to the fixed destinations |
| Shift + an empty slot | Capture the Look or Stack preset shown in the capture settings and assign it to that slot |
| Shift + an occupied slot | Preview replacement. Repeat the same modified tap to confirm |
| PAD 4 / Shift + PAD 4 | Next / previous slot page |

Use the nine existing slots in physical order: 13–15, 9–11, 5–7. The three right-side keys pair Stack with Author, Fixtures with Looks, and Parameters with Recorder. The bottom row handles Shift, Undo, and Page in Looks. The screen shows the capture kind, scope and assigned names. Default quick capture to Look and display its exact scope. The next available default name is editable on the MPC or in Studio.

Use dim gray for empty, violet for saved, mint for the last successful recall, slow amber for pending replacement, and a short red flash for a rejected action. Show the reason on screen. Cancel pending replacement on timeout, mode change, or another slot press. Pad RGB reflects Schéma slot state. Verified USB updates preserve the Pocket’s note mapping. MPC USB host access and Bluetooth RGB still need hardware verification.

Allow performance recall while playing after a Key 37 test. Save and replace stay on the editor/control path. The current navigation socket follows stopped editing, so live recall needs its own dispatch path to the Master’s control thread. Initially use immediate recall. Beat/bar scheduling and crossfades can follow once the renderer has a reliable boundary and transition model.

## Transaction and first spike

The Master resolves saved fixture IDs, validates dependencies, previews the exact target layers and applies the whole operation on one revision. Reuse the Rust content entries and the existing revision guard. Capture the prior values for one Undo. Treat a missing fixture or incompatible target as a failed recall with no partial output. In the editor, allow an explicit remap or a revised look. Show the accepted revision and update Pocket feedback only after acknowledgement. Keep DMX driven by the existing Master output owner while the content changes.

First spike one preset applied to two fixtures with different tap assignments. Then capture both as a look and recall it on a single pad. Verify that both fixtures update on the same published revision, patch addresses remain stable, Undo restores both, and save/reopen retains the look and its slot. Reject a deleted fixture and a stale preview without changing either fixture. Capture the USB-DMX frame cadence during recall. Reuse the same transaction when the Studio live-edit adapter is ready.
