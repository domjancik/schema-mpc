# Property drivers on the Key 37

A property driver is an ordinary Schéma stack attached to one property, independently of the block's regular inputs. Session already stores these trees in the Rust project, evaluates them, and accepts them from Studio. Its native macro mapping already writes a two-block driver, Macro into Map To. The native editor currently flattens the fixture's main tree and directs custom driver editing back to Studio.

## Stack and inspector

Replace **Assign macro** beside the selected property with **Drive…**. Keep the existing macro lane and range editor one step away. A single entry point covers three states.

| State | Next to the value | Drive opens |
| --- | --- | --- |
| Manual | Drive… | **Macro**, **Audio tap**, **Custom stack** |
| Macro | ∿ **M2: Drive** | **Edit mapping**, **Open as stack**, **Clear driver** |
| Custom | ∿ **Driver stack** | The driver's grid, with clear in its root actions |

The inspector shows the driven value as a read-only meter with a ∿ badge. The manual value editor returns when the driver is cleared. Give a driven block a small static ∿ badge in its card chrome and show the badge on the specific property rows in Detail. A block with three driven properties needs one badge at Compact. Q1 continues to select a block, Q2 a property, Q3 edits a manual value, and Q4 selects an input seam. On a driven owner property, Q3 has no write action and the inspector labels it **Driven**. In the existing Macro mapping screen, Q2/Q3/Q4 remain lane, minimum, maximum. Keep one hardware Q-Link page.

### Driver view

The driver opens in the existing Stack tab. Use the same two-pane grid and inspector, including connected card shells, zoom, input seams, picker, and optional live feedback. Put a breadcrumb strip in the grid header between the zoom and Live controls, replacing the single fixture field while inside a driver. Keep the full owner and property also visible in the driver target row. Example at 1280×800:

~~~text
 − Compact +     Front Wash › Dim › ∿ Amount          Live on
 ┌─ Driver stack ───────────────────────┐  ┌─ Selected block ──────────┐
 │    Peak Power   Tap 1               │  │ Map To                    │
 │         ↳ AttackDecay              │  │ [    Minimum │ Maximum  ] │
 │                  ↳ Map To          │  │ Minimum  0.15          Q3 │
 │                                     │  │ Input seam             Q4 │
 │    → Dim / Amount          0.42    │  │ Add input  Insert  Exchange│
 └─────────────────────────────────────┘  └────────────────────────────┘
~~~

The arrows above describe the input order. The renderer uses the existing touching Schéma card geometry. The footer target row is a lightweight label and live value, outside the editable grid. It names the owner and property even when the selected block is several steps away from the driver root. Show an abbreviated fixture and keep the last owner and property visible when a long path overflows. A tappable **…** reveals older ancestors in a list. The top-right Pocket guide stays in place.

- Tap **Dim** or the in-view Back control to return to Dim with **Amount** selected. Restore the parent scope's selected block, zoom, scroll, and seam. Tap **Front Wash** to return to the fixture stack root. In the root view the fixture selector still switches fixtures.
- A driver on the smoothing block's Release opens a nested scope with **Front Wash › Dim › ∿ Amount › AttackDecay › ∿ Release**. Back returns one scope and selects Release. The breadcrumb is visible during picker use and never performs a project edit.
- Show the selected driver node through the usual inspector. In the grid, **Insert below** on the driver root wraps that root inside the property. The footer target row never becomes an insertion seam. Deleting the final driver root requires the same clear confirmation as the owner property. A one-child wrapper can promote its child. A multiple-input root offers full-driver removal explicitly.

## First audio-reactive setup

1. Select **Front Wash › Dim › Amount**, then **Drive… › Audio tap**. Pick **Tap 1 Peak** and see whether it is receiving. Choose RMS instead via an Audio Stack export when the signal originates inside Audio Stack.
2. Choosing a source attaches the starter tree in one project edit. Use **Peak Power → AttackDecay → Map To**. A proposed starting range for a Dim amount is **0.15–1.00** with fast attack and slower release. Only use endpoints the target actually accepts. The starter opens focused on Map To so its endpoints are immediately available.
3. Use Q1 to select Peak Power or AttackDecay, Q2 to choose Slot, Attack, or Release, and Q3 to edit with the existing property controls. The map and envelope are visible blocks. Use **Custom stack** to start with any supported scalar source, including Macro, LFO, constant, or a supported MIDI control source. Canceling its picker leaves the property manual.
4. The target row can show e.g. **Tap 1 silent** separately from **Tap 1 unavailable** once the existing provider supplies freshness. Silence is a valid zero. Use the source's current fallback on disconnect and leave edits armed through reconnect. Keep the last monitored value visibly stale when the engine is paused. On clear, preserve the last effective value, or the stored manual value if no valid effective value was observed. Confirm clear for the whole tree and make the removal one undoable edit.

For a first pass, use the existing Rust driver's float, integer, Boolean and supported ordinal semantics. Check eligibility and allowed range by catalog plus actual runtime coercion. The engine commonly clamps to 0–1. A pitch, timing, or multi-choice slider with a wider UI range must show the supported range or omit the Drive action until the destination contract supports it. Color, vector, and text targets stay on their current editors. Preserve the engine's owner-before-driver timing and existing persisted macro assignments. Opening a macro as a stack changes only the view. Existing macro-shape recognition determines whether the compact range editor still applies after graph edits.

## SMC-PAD Pocket

Keep the current Author grid, arrows, category and subcategory picker, and mode shortcuts. Access the driver from **Author → Properties** via the existing printed PAD 7 shortcut. In Properties, PAD 9/11 choose the property, PAD 14/6 nudge a manual value, and PAD 10 keeps direct Pocket mapping. **Shift (PAD 1) + PAD 10** becomes **Drive** only within Properties. The mini guide shows **Drive** in the center while Shift is held. A property with no driver opens the source chooser, while an existing custom driver opens its grid. An existing macro first opens its compact mapping actions.

For the new source chooser, the top row gives direct choices. The chooser takes over the guide and native inspector just like the block picker.

| PAD 13 | PAD 14 | PAD 15 | PAD 16 |
| --- | --- | --- | --- |
| Macro | Audio | Stack | — |

Within Audio, page the available sources using the existing picker convention. Use printed PAD 3 for Back in the chooser. In the driver grid, the cursor and add/remove modifiers work as in Author. On PAD 3 in driver Author, return to the owning property's **Properties** mode. Inside its block picker, PAD 3 closes the picker first. Inside Properties, PAD 3 first closes Properties. Touch takes over the cursor as it does elsewhere and retains the driver scope. The full Pocket help describes this path.

Use violet for the driver context and retain role-specific picker colors, with mint for the active selection. Mirror compact words or symbols in the existing 4×4 guide. An occupied mapping stays distinct from an empty slot. A direct Pocket assignment to the driven owner cannot override it. Offer **Open driver** and let the player map a manual parameter inside the driver, such as Map To Maximum. This also makes the existing MiniLab hold expression workflow useful for live adjustment of the modulation depth.

## Model and performance

- Share Stack layout, picker, renderer, editor and Pocket behavior between fixture and driver scopes. The UI context is fixture ID, layer, a trail of stable owner-node ID and property key pairs, and selected node ID. Resolve it against the authored snapshot. The existing first-layer Session view remains the default. Do not create a second graph store or a second control surface.
- Mutations capture owner and node IDs, scope and relevant revision. Never resolve a delayed Q-Link or pad edit against a row index in the newly selected scope. Reset relative controls on scope changes, and cancel a picker if its destination was removed by Studio. After a concurrent removal, unwind to the nearest valid breadcrumb and select its surviving owner or root. Use existing command and revision infrastructure with atomic root replacement or promotion preserving surviving IDs. New drivers use the standard SetDriver transaction. Coalesce a continuous edit into one undo gesture.
- Keep browsing and breadcrumb changes local. Commit accepted edits directly to the running shared engine and project state. Never replay a preview evaluator over a stateful envelope to render the driver meter. Read its existing evaluation output, only while visible, at the same capped rate as Live feedback. Keep the grid skin footprint flat and use the existing periodic evaluator. No new background worker per driver.
- Start with Session. The same inspector and navigation interaction can be shared with Audio Stack. Running drivers inside Audio Stack needs a separate DSP design for publication, modulation rate, smoothing and callback cost. The Session runtime's control-rate behavior is the right target for fixture parameters.

## Milestones and checks

1. **Navigate existing drivers.** Open a Studio-authored nested fixture driver on the Key 37. Check breadcrumbs and Back, zoom restore, parameter readout and existing Macro mappings. Delete a parent through Studio while the nested view is open and verify a safe unwind. Q-Link and Pocket map layout stay intact.
2. **Author one complete audio-reactive driver.** On a test fixture, attach Tap 1 to Dim Amount, tune the envelope and range, add/exchange/wrap a block, clear and undo. Verify output with a changing Tap signal and verify save/reload including a nested driver. Measure published parameter changes, CPU and maximum audio callback time with Live on and off and the Viewer disconnected.
3. **Author and perform from Pocket.** From Author, select the owner property, open or create its driver, edit a block, map a driver parameter to a pad, use MiniLab expression, then return to the same owner property during playback. Verify the 4×4 guide, physical LED roles, and transitions after reconnect. Repeat with another fixture to catch scope or stale-destination bugs.
