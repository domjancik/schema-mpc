# Moving blocks in the Key 37 Stack

Proposed interaction for Schéma Session and Audio Stack. Match the canonical Stack's interlocking shells, ordered inputs, and projected layout. The first release should move and reorder whole branches within the active Stack.

## Pick up, aim, release

1. **Pick up from the grab handle.** Reuse the Studio grab glyph in the selected block's top-right chrome. Tapping a block body still selects it, the property values remain editable, plus buttons still open the picker, and empty canvas is reserved for navigation. Use a touch-sized hit area for the handle even at Compact zoom. Start the drag when the finger crosses a small movement threshold. A tap on the handle opens **Move branch**, which also works without dragging.
2. **Aim at an input seam.** Dim the source in place and show a small floating block title above the finger, with a count when it carries hidden descendants. Highlight the active gap and show its meaning, for example **Add → between Oscillator and Sample**. Use the actual keyed shells to preview the resulting tree. Keep the original hit map stable as the projected shells make room. Draw the target label and insertion line on top, clear of the finger. Give the current target a small retention margin so seams do not flicker when the finger rests on a boundary.
3. **Release to place.** Commit only when the release lands on the active valid target. Releasing over the source, a blocked seam, or outside the canvas cancels. **Cancel** also stays available throughout the gesture. After a move, follow the branch at its new position, keep it selected, and offer **Undo**.

## What the seams mean

| Target | Result |
| --- | --- |
| Gap before, between or after a parent's inputs | Insert at that ordered input boundary. Within the same parent, this reorders the branch. For an empty parent the one available input is the seam. |
| Folded destination | Expose a single labeled **Append inside** target when the parent can accept the branch. Expand explicitly to choose a different input. A folded source moves with all its hidden descendants. |
| Another block's output seam | Reserve for a second pass. A deliberate **Wrap with [block]** mode can insert a compatible, single-input block under the target so that the target becomes its input. Require a valid source removal and a compatible signal type. |
| Block body | Leave this area free of structural drop actions. Keep **Exchange** and replacement as explicit commands. |

For example, grab **Sample** and drop it in the gap before **Oscillator**:

```text
Before                              After dropping on the first seam

Oscillator   Sample   Input         Sample   Oscillator   Input
    └──────────┼────────┘               └─────────┼─────────┘
              Add                                Add
```

A separate **Move only this block** action can promote its former children when the source parent has compatible capacity. Keep the selected move mode visible.

## Wide stacks and fallback controls

- Keep the drag in the current zoom. When a finger stays in a narrow edge band, pan the canvas slowly in that direction. Edge panning alone never arms a drop. Refresh the hit map as the viewport moves and suspend target arming until an actual seam is under the finger again.
- Apply a minimum touch hit size at all zoom levels. When expanded hit areas overlap, prefer the exact seam, then the nearest valid seam. If Compact cannot reliably distinguish two seams, use the selected destination controls or zoom in.
- Keep **Move branch** as a first-class touch and Q-Link workflow. Mark the source with one tap, select a destination parent with Q1 or touch, choose the highlighted input seam with Q4, then tap **Place**. Scope this temporary Q4 mapping to Move mode and restore the normal mapping on exit. Switching Stack, fixture, or editor tab cancels the pending move.

## Shared edit contract

Represent the move by stable source and destination IDs, an ordered input boundary, and the captured graph revision. When possible anchor the boundary to the input that follows it so same-parent reorder resolves after removing the source. Reuse the existing backend validators through a common edit and preview contract. Session's native route currently appends through the Rust worker. Audio Stack's C++ graph already accepts an input slot. Extend the Session path to speak the same ordered destination, with one shared native interaction in both skins.

During preview, the saved graph and live output keep using the original routing. On release, revalidate graph revision, cycle safety, input capacity, and signal compatibility. Preserve block IDs, driver bindings, and exports. A stale edit cancels with **Stack changed. Pick up again.** A committed move is one undoable operation. Audio publishes the result through its graph handoff, with planning and validation off the render callback. Session continues sending the last committed routing until the new graph is ready.

## First hardware spike

The public MPC skin reference documents **Mouse Down**, **Double Click**, and **Enter Pressed** actions plus a two-coordinate **XYPad**. It does not document a general pointer-up/cancel hook. Probe a grab-sized control on the Key 37 for contact start, continuous X/Y over different components, release versus cancellation, and behavior when changing tabs. Check that these bindings do not become host automation or steal Q-Link input.

Ship the exact-seam **Mark → Place** flow in both plugins if reliable release is unavailable. Avoid using a quiet period in parameter updates as a release signal. A motionless finger and a lift are different states.

The first native test should reorder three siblings, move a folded branch to another parent, reject a cycle and a full or incompatible input, and cancel cleanly when leaving the canvas. Repeat at Compact zoom, with live feedback and playback running. Verify saved project recall, one-step undo, and stable audio/DMX during hover. Compare the same operations on Session and Audio Stack.
