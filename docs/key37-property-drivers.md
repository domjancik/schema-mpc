# Property drivers on the Key 37

A property driver is an ordinary Schéma stack attached to one property, independently of the block's regular inputs. Session stores these trees in the Rust project, evaluates them, and accepts them from Studio. Older native macro mappings are stored as a Macro block feeding Map To. Existing projects keep that behavior until their range is edited.

Session 0.1.74 adds native driver scopes and the shared output range. Select a property in Stack, then choose **Drive…** to add a Macro, Audio Tap, or Custom stack. An attached driver has **Range** and **Edit stack**. Rotate Q3/Q4 for the two endpoints or double-tap the endpoint number for exact entry. The repeated endpoint changes settle into one commit after a short idle interval. **Done** also commits the current setting. The breadcrumb button goes back to the owner property.

The Key 37 screenshots show the [source chooser](evidence/2026-11-28-key37-session-0.1.74-driver-source.png), [output range](evidence/2026-11-28-key37-session-0.1.74-driver-range.png), and [scoped Stack](evidence/2026-11-28-key37-session-0.1.74-driver-stack.png). The isolated ARM VST harness verified exact entry, Q4 during playback, and injected Pocket and MiniLab messages for mapping and moving an endpoint. The worker suite verified save/reload, clear and undo, wrapper promotion, nested ranges, and unwinding after a Studio removal.

## Stack and inspector

Replace **Assign macro** beside the selected property with **Drive…**. Keep the existing macro lane and range editor one step away. A single entry point covers three states.

| State | Next to the value | Drive opens |
| --- | --- | --- |
| Manual | Drive… | **Macro**, **Audio tap**, **Custom stack** |
| Macro | ∿ **M2: Drive** + **Range** | **Output range** with lane selection, **Open as stack**, **Clear driver** |
| Audio or custom | ∿ **Driver** + **Range** | **Output range**, **Edit stack**, **Clear driver** |

The inspector shows the driven value as a read-only meter with a ∿ badge. The manual value editor returns when the driver is cleared. Give a driven block a small static ∿ badge in its card chrome and show the badge on the specific property rows in Detail. A block with three driven properties needs one badge at Compact. Q1 continues to select a block, Q2 a property, Q3 edits a manual value, and Q4 selects an input seam. On a driven owner property, Q3 has no write action and the inspector labels it **Driven**. In the range editor, Q3 and Q4 are the two endpoints for every driver. Macro keeps Q2 for lane selection. Keep one hardware Q-Link page and show its current assignments while the range editor is open.

### Quick output range

Put a tappable **Range 0.15 → 1.00** chip beside the driven property value and in the driver grid's target row. Both open the same compact editor without changing the selected card or breadcrumb. Use the existing property ruler and exact-entry controls. Show **At 0%** and **At 100%** in the destination property's units. Q3 adjusts the first endpoint and Q4 adjusts the second. Either endpoint can be higher, and equal endpoints hold a fixed result. Discrete destinations use their actual choices where supported. Show one small source playhead and the current mapped value so the direction and depth are visible while playing.

Make this range part of the property-driver attachment. The graph produces a scalar, the attachment clamps and maps the source interval to the endpoints, and the engine converts the result to the destination property type. Start with a 0–1 source interval, as in the original Schéma driver's default. Keep input shaping such as compression, smoothing and calibration in the graph. A source-interval editor can be added later if users need it. Every attachment, including a nested one, gets its own independent range. Changing a range or replacing the source retains the other half of the attachment and preserves the state of unchanged driver nodes.

Mainline Rust Schéma stores optional `driver_ranges` on the owning block as of commit `eaa1f5c9`. Native Session applies that contract to its pinned engine. Projects and ScenicScript save the endpoints. Older custom graphs without range data retain their previous evaluation, including existing Map To blocks. The recognized legacy Macro wrapper exposes its original endpoints until the first edit. At that point Session migrates it to a Macro source with an attachment range in one transaction. Custom graphs acquire an explicit attachment range on their first range edit.

### Driver view

The driver opens in the existing Stack tab. Use the same two-pane grid and inspector, including connected card shells, zoom, input seams, picker, and optional live feedback. Put a breadcrumb strip in the grid header between the zoom and Live controls, replacing the single fixture field while inside a driver. Keep the full owner and property also visible in the driver target row. Example at 1280×800:

~~~text
 − Compact +     Front Wash › Dim › ∿ Amount          Live on
 ┌─ Driver stack ───────────────────────┐  ┌─ Selected block ──────────┐
 │    Peak Power   Tap 1               │  │ AttackDecay                │
 │                                     │  │ [      Attack │ Decay   ] │
 │         ↳ AttackDecay              │  │ Decay  0.25            Q3 │
 │                                     │  │ Input seam             Q4 │
 │    → Dim / Amount   0.42  .15→1.0  │  │ Add input  Insert  Exchange│
 └─────────────────────────────────────┘  └────────────────────────────┘
~~~

The arrows above describe the input order. The renderer uses the existing touching Schéma card geometry. The footer target row holds the target label, live value and Range chip outside the editable grid. It names the owner and property even when the selected block is several steps away from the driver root. Show an abbreviated fixture and keep the last owner and property visible when a long path overflows. A tappable **…** reveals older ancestors in a list. The top-right Pocket guide stays in place.

- Tap **Dim** or the in-view Back control to return to Dim with **Amount** selected. Restore the parent scope's selected block, zoom, scroll, and seam. Tap **Front Wash** to return to the fixture stack root. In the root view the fixture selector still switches fixtures.
- A driver on the smoothing block's Decay opens a nested scope with **Front Wash › Dim › ∿ Amount › AttackDecay › ∿ Decay**. Back returns one scope and selects Decay. The breadcrumb is visible during picker use and never performs a project edit.
- Show the selected driver node through the usual inspector. In the grid, **Insert below** on the driver root wraps that root inside the property. The footer target row never becomes an insertion seam. Deleting the final driver root requires the same clear confirmation as the owner property. A one-child wrapper can promote its child. A multiple-input root offers full-driver removal explicitly.

## First audio-reactive setup

1. Select **Front Wash › Dim › Amount**, then **Drive… › Audio tap**. Pick **Tap 1 Peak** and see whether it is receiving. Choose RMS instead via an Audio Stack export when the signal originates inside Audio Stack.
2. Choosing a source attaches the starter tree in one project edit. Use **Peak Power → AttackDecay** with a proposed attachment range of **0.15 → 1.00**, fast attack and slower release. Only use endpoints the target actually accepts. Open the range editor first so its endpoints are immediately available.
3. Use Q1 to select Peak Power or AttackDecay, Q2 to choose Slot, Attack, or Decay, and Q3 to edit with the existing property controls. The envelope is a visible block and the final output range stays in the target row. Use **Custom stack** to start with any supported scalar source, including Macro, LFO, constant, or a supported MIDI control source. Canceling its picker leaves the property manual.
4. The target row can show e.g. **Tap 1 silent** separately from **Tap 1 unavailable** once the existing provider supplies freshness. Silence is a valid zero. Use the source's current fallback on disconnect and leave edits armed through reconnect. Keep the last monitored value visibly stale when the engine is paused. On clear, preserve the last effective value, or the stored manual value if no valid effective value was observed. Confirm clear for the whole tree and make the removal one undoable edit.

For a first pass, use the existing Rust driver's float, integer, Boolean and supported ordinal semantics. Check eligibility and allowed range by catalog plus actual runtime coercion. The engine commonly clamps to 0–1. A pitch, timing, or multi-choice slider with a wider UI range must show the supported range or omit the Drive action until the destination contract supports it. Color, vector, and text targets stay on their current editors. Preserve the engine's owner-before-driver timing and existing persisted macro assignments. Opening a macro as a stack changes only the view. Macro-shape recognition determines whether the lane shortcut applies. The range editor stays available after changing the driver graph.

## SMC-PAD Pocket

Keep the current Author grid, arrows, category and subcategory picker, and mode shortcuts. Access the driver from **Author → Properties** via the existing printed PAD 7 shortcut. In Properties, PAD 9/11 choose the property, PAD 14/6 nudge a manual value, and PAD 10 keeps direct Pocket mapping. **Shift (PAD 1) + PAD 10** becomes **Drive** only within Properties. The mini guide shows **Drive** in the center while Shift is held. A property with no driver opens the source chooser. An already driven property opens its quick range editor, with a pad action to enter the stack.

For the new source chooser, the top row gives direct choices. The chooser takes over the guide and native inspector just like the block picker.

| PAD 13 | PAD 14 | PAD 15 | PAD 16 |
| --- | --- | --- | --- |
| Macro | Audio | Stack | — |

Within Audio, page the available sources using the existing picker convention. Use printed PAD 3 for Back in the chooser. In the driver grid, the cursor and add/remove modifiers work as in Author. On PAD 3 in driver Author, return to the owning property's **Properties** mode. Inside its block picker, PAD 3 closes the picker first. Inside Properties, PAD 3 first closes Properties. Touch takes over the cursor as it does elsewhere and retains the driver scope. The full Pocket help describes this path.

Use violet for the driver context and retain role-specific picker colors, with mint for the active selection. Mirror compact words or symbols in the existing 4×4 guide. An occupied mapping stays distinct from an empty slot. A direct Pocket assignment to the driven owner cannot override it. In the range editor, PAD 9/11 select **At 0%** or **At 100%**, PAD 14/6 adjust the endpoint, Shift gives fine adjustment, PAD 10 maps the selected endpoint to a pad, and PAD 3 returns. Use **Edit stack** on PAD 7. A pad assignment is bound to the owner property and endpoint. This makes MiniLab hold expression available for modulation depth even after replacing the driver's source graph.

## Model and performance

- Share Stack layout, picker, renderer, editor and Pocket behavior between fixture and driver scopes. The UI context is fixture ID, layer, a trail of stable owner-node ID and property key pairs, and selected node ID. Resolve it against the authored snapshot. The existing first-layer Session view remains the default. Do not create a second graph store or a second control surface.
- Mutations capture owner and node IDs, scope and relevant revision. Never resolve a delayed Q-Link or pad edit against a row index in the newly selected scope. Reset relative controls on scope changes, and cancel a picker if its destination was removed by Studio. After a concurrent removal, unwind to the nearest valid breadcrumb and select its surviving owner or root. Use existing command and revision infrastructure with atomic root replacement or promotion preserving surviving IDs. New drivers use the standard SetDriver transaction. Coalesce a continuous edit into one undo gesture.
- Keep browsing and breadcrumb changes local. Commit accepted edits directly to the running shared engine and project state. Never replay a preview evaluator over a stateful envelope to render the driver meter. Read its existing evaluation output, only while visible, at the same capped rate as Live feedback. Keep the grid skin footprint flat and use the existing periodic evaluator. No new background worker per driver.
- Start with Session. The same inspector and navigation interaction can be shared with Audio Stack. Running drivers inside Audio Stack needs a separate DSP design for publication, modulation rate, smoothing and callback cost. The Session runtime's control-rate behavior is the right target for fixture parameters.

## Milestones and checks

1. **Navigate existing drivers.** Open a Studio-authored nested fixture driver on the Key 37. Check breadcrumbs and Back, zoom restore, parameter readout, existing Macro mappings and the shared Range entry points. Delete a parent through Studio while the nested view is open and verify a safe unwind. Q-Link and Pocket map layout stay intact.
2. **Author one complete audio-reactive driver.** On a test fixture, attach Tap 1 to Dim Amount, tune the envelope and range, add/exchange/wrap a block, clear and undo. Verify output with a changing Tap signal and verify save/reload including independent nested ranges. Swap the source graph and verify that the output range survives. Measure published parameter changes, CPU and maximum audio callback time with Live on and off and the Viewer disconnected.
3. **Author and perform from Pocket.** From Author, select the owner property, open or create its driver, edit a block, map a driver parameter to a pad, use MiniLab expression, then return to the same owner property during playback. Verify the 4×4 guide, physical LED roles, and transitions after reconnect. Repeat with another fixture to catch scope or stale-destination bugs.
