# Schéma Pad Pocket prototype

This standalone program emits physical M‑VAVE SMC‑PAD Pocket actions as JSON lines. It accepts one explicit ALSA source, independent of MPC MIDI track routing. It can send navigation to a stopped Session Master or Audio Stack over a local socket. Recorder commands can optionally go straight to the Schéma desktop recorder.

## Native Session controls

Open the Session Master, press its Session soft key again for **Pocket**, and enable **Pocket control**. The Pocket page shows the sixteen actions in physical order. Connected Session, Stack, Scene and Patch views show a smaller 4×4 guide. The Pocket Author cursor stays active during playback, including when adding, exchanging, or deleting blocks. Touch authoring and controller disconnect return control to the standard editor.

In Author, **Edit + Down** inserts one block below the block under the cursor. **Edit + Up** inserts between the hovered parent and the input under the cursor, keeping the other inputs in order. The picker labels this **Lift input** and marks the chosen connector. On a leaf, **Edit + Up** adds its first input above it.

Session 0.1.59 adds reference topics on the Pocket page. **Follow pads** shows directions for the current mode, including the block picker and property controls. The other topics can be browsed by touch even with the Pocket disconnected. They leave the live mode and the pad assignments alone. In Stack and the picker, PAD 4 lights only when another page is available in the current direction. Hold Shift to page back.

On the physical Key 37 the guide showed Author instructions while the pads stayed in Stack when the Author reference was selected. Follow pads then showed the live Author map. [Reference topic](../../docs/evidence/2026-11-27-key37-pocket-guide-author-reference.png) · [Live Author mode](../../docs/evidence/2026-11-27-key37-pocket-guide-author-live.png)

Session 0.1.60 uses different colors for Author navigation, insertion, removal, properties and Undo. Its Bluetooth bridge groups changed RGB records into as few acknowledged writes as the negotiated payload allows. It leaves non-RGB bytes intact. If the pad rejects a grouped write, the bridge uses individual writes without inter-pad frame delays.

Starting with 0.1.58, the Session Master starts the packaged Pocket bridge automatically. Pair the Pocket using the MPC's Bluetooth MIDI settings. The Master reconnects when the Pocket's ALSA address changes. **Pocket control** arms native navigation, mappings and the hardware colors. The separate **Pads** switch controls the legacy MPC pad path.

| Right-column key | Tap | Hold Shift while tapping |
| --- | --- | --- |
| PAD 16 | Stack | Author |
| PAD 12 | Fixtures | Looks |
| PAD 8 | Parameters | Recorder |

Hold PAD 1 for Shift. In Author, use the directional cross to traverse the native grid. Hold PAD 13 and press a direction to add at an input, wrap below, or insert before or after a sibling. Edit + center exchanges the block. Hold PAD 5 + center to remove a block and keep its inputs. PAD 2 undoes the last structural edit. PAD 7 opens Properties. Select a property with Left/Right, adjust it with Up/Down, and press center to map it. Up/Down moves floating values by 5% of the full range. Hold Shift for 1% steps. Integer and choice fields move one step per press. PAD 3 returns from the mapping bank to Properties.

In Fixtures, Shift-tap fixtures to mark multiple capture or apply destinations. Shift + PAD 3 clears those marks. In Looks, PAD 2 switches between Look and Stack preset capture. Shift + a slot saves it, twice for a replacement. An ordinary slot press recalls it. PAD 3 undoes the last recall while its graph revision is current. Native slots store layer-one content and the captured source Tap values. Native saves retain both slots and parameter bindings in the MPC project.

For standalone debugging, launch the MIDI bridge with `SCHEMA_POCKET_MINILAB=1 sh run-pocket.sh ./schema-pad-pocket --editor session --native-pads`. The packaged launcher reads the Recorder insert's configured destination if present. The native guide and Bluetooth hardware feedback use the same mode and selection state. Bluetooth lighting uses a separate BlueZ GATT connection to the Pocket's editor service. It matches the device's saved pad note layout before writing, uses the volatile RGB fields and restores the previous colors on a normal stop. The Windows USB demo continues to support USB lighting. [Pocket Bluetooth protocol](https://github.com/SageSchiller/thump#how-the-pad-lights-work)

## Legacy pad map

The grid is three rows high and four columns wide by default. In 3×3 mode, the right column switches modes.

| Physical row, top to bottom | 3×4, left to right | 3×3, left to right |
| --- | --- | --- |
| Top | 1 · 2 · 3 · 4 | 1 · 2 · 3 · Stack |
| Middle | 5 · 6 · 7 · 8 | 4 · 5 · 6 · Fixtures |
| Third | 9 · 10 · 11 · 12 | 7 · 8 · 9 · Recorder |
| Bottom | Shift · Record · Stop · Page | Shift · Record · Stop · Page |

Hold Shift for alternate selection, Shift+Record for a marker, or Shift+Page for the previous page. Page wraps through four pages by default. Use `--pages` to match the consumer's available pages. Selection and alternate-selection events give a zero-based logical `slot` across all pages. The `pad` is the zero-based physical index in top-to-bottom, left-to-right order. Where an action has no pad or slot, the respective field is -1.

The default profile assumes channel 10, physical PAD1–16 sending note numbers 36–51 in order, and input pads programmed as momentary Notes. The quick-start shows this channel and note for PAD1. Banks and saved profiles can differ. Use `--channel` and `--notes` to supply the actual bank, listing 16 distinct note numbers starting at the upper-left pad. Normal Note Off and zero-velocity Note On release a pad. Held duplicates, CC and aftertouch do not trigger actions. [Pocket user manual](https://manualf.oss-cn-hongkong.aliyuncs.com/manual/MIDI-KEYBOARD/SMC-PAD-POCKET.pdf)

## Build from the repository root

~~~sh
zig c++ -target arm-linux-gnueabihf.2.31 -mcpu=cortex_a17 -std=c++17 -O2 multi/pad-pocket/main.cpp -ldl -o schema-pad-pocket
zig c++ -std=c++17 -UNDEBUG multi/pad-pocket/map_test.cpp -o schema-pad-pocket-test
zig c++ -std=c++17 -UNDEBUG multi/pad-pocket/editor_selection_test.cpp -o schema-pocket-selection-test
~~~

Build `main.cpp` without the ARM target and `-ldl` on Windows for offline replay. The normal Linux build needs `libasound.so.2` at runtime for live MIDI, with no `aseqdump` or `aconnect` dependency.

## Offline replay and live smoke

With no `--source`, the program reads replay events from standard input. This starts no ALSA or network connection.

~~~sh
printf 'on 10 48 100\non 10 48 0\non 10 36 100\non 10 37 100\noff 10 36 0\nreset\n' |
  ./schema-pad-pocket --layout 3x3 --feedback-json
~~~

1. Connect one Pocket over USB. Use `./schema-pad-pocket --list` to locate its readable ALSA port and confirm that it identifies the Pocket. A compatible Bluetooth backend may also expose a port. This program does not pair the device itself.
2. Run `./schema-pad-pocket --source 24:0 --layout 3x3 --feedback-json`, substituting the reported port. `--alsa-device default` selects the ALSA sequencer instance, and `--source` selects the hardware port on it.
3. Move through the three modes, try Page and Shift+Page, and check the emitted slot, `shifted`, and desired-color feedback. Simultaneous host input and this listener are expected when the controller is already a shareable ALSA sequencer source. The program creates an ordinary read subscription and opens neither a raw MIDI device nor a MIDI output. On Key 37, physical Pocket presses reached this listener while the MPC app kept a separate subscription to the same Bluetooth ALSA port. On a reported disconnect, the listener clears the held state and exits. [ALSA sequencer subscriptions](https://www.alsa-project.org/alsa-doc/alsa-lib/group___seq_subscribe.html)
4. To enable recorder control, add `--recorder-ip DESKTOP_IPV4 --recorder-token-file /path/to/token`. The desktop recorder must already accept the MPC source IP on UDP 19111 and have the matching token. Use a restricted file containing 32 hex characters. Record, Stop and Shift+Record each send one request. The JSON result shows whether that request was accepted, busy, unavailable, unreachable or timed out. Acceptance means queued by the recorder. Confirm actual record/save state in Recorder. Command feedback can wait up to 200 ms on a failed request.
5. If MPC host routing is already configured for this source, validate that host actions and this listener both receive a note. Use a test project and an unassigned channel for recorder control if those same notes are also mapped to an MPC instrument.

## Bluetooth reconnect on Key 37

Run the wrapper to rediscover the exact Pocket Bluetooth port after its ALSA client number changes. It waits if the controller is absent or the name is ambiguous. Use an explicit port for wired USB or for a different Bluetooth display name.

~~~sh
sh run-pocket.sh ./schema-pad-pocket --layout 3x3 --editor session
~~~

The pilot's SD tools are in /media/MPC-KEYS-37/.schema-tools. The unit schema-pocket-session is transient and uses the Session editor profile. It survives an MPC app restart. After a full hardware reboot, reconnect the Pocket in MPC Bluetooth preferences and start the listener again. If execution from the SD card is denied during startup, copy the binary to executable temporary storage and use that absolute path in the wrapper. Recorder button actions are optional; the editor-only service has no recorder token.

## Native editor navigation

Run the listener with `--editor session` or `--editor audio` and one explicit ALSA source. In the corresponding plug-in, enable Pads with playback and recording stopped. Use one armed instance of each editor. Only the Session Master can receive Session navigation.

- Stack mode indexes the active stack in graph order, from its root through its unfolded branches. The selected block comes into view. Empty slots leave selection where it is.
- Fixtures mode selects by the Session fixture list, including from the Stack screen. The first eight slots cover its current eight-fixture limit.
- An open picker, active branch move, or modal editor takes precedence over Pocket selection. Shift alternatives remain available as JSON events. Picker choices, graph edits, fixture creation and deletions require the native editor's controls.
- Starting playback closes the selection socket. Audio Stack also turns Pads off. If the MPC itself is routing the same Pocket notes into a plug-in's pad editing inputs, remove that route for this profile.
- On the physical Key 37, Pocket Stack mode changed the selected block from Dim to AttackDecay. Fixtures mode switched the active stack from Fixture 2 to Tap 1 dimmer after the Bluetooth reconnect.
- The local Unix datagram accepts navigation only from the same effective Linux user. It carries no graph commands or network recorder token. If the listening plug-in is not armed, the controller reports that the editor is unavailable. JSON action emission continues independently.

## Quick parameter mapping in Session

Open Stack in the Session Master. Start the bridge with the Pocket and MiniLab main ALSA MIDI sources, for example:

~~~sh
schema-pad-pocket --source 130:0 --minilab 20:0 --layout 3x3 --editor session
~~~

To discover both controllers by name after reconnect on this Key 37, set SCHEMA_POCKET_MINILAB=1 when running run-pocket.sh with --editor session.

1. On the MPC, tap **Pocket control**. With the MiniLab profile, press the controller's printed **PAD 8** for Parameters mode. Shift + PAD 8 selects Recorder mode.
2. Select a block and property on the MPC. Tap **Map next pad**, then tap a Pocket pad. The top-left pad is printed **PAD 13**. The footer uses the printed labels. Repeat to replace an assignment, or hold Shift while tapping a pad to map in one gesture.
3. Release the pad after mapping. Hold it by itself and move the MiniLab modulation strip (CC 1 by default) or an expression control on CC 11 to set the mapped property. Move the pitch strip to nudge it. Its centered return is ignored. Releasing the pad stops edits.
4. Use **PAD 16** to return to Stack navigation or **PAD 12** for Fixtures. Enable **Pads** and stop transport for navigation. **Pocket control** independently arms parameter edits and can be turned off underneath the stack.

The MPC footer shows empty slots in gray, mapped slots in violet, and the held slot in teal. Holding a mapped pad also opens its target block and property. Numeric, switch, and enum properties are supported. Color fields and properties with another active driver retain their existing editors. Mappings belong to the open Session and are reset on project reload. Changed property values use the normal project save path.

## LEDs

### USB mapping demo on Windows

Run `python multi/pad-pocket/demo_usb.py --probe C:/Users/magne/dev/scnq-schema/codex/tooling/pocket-usb-probe.py --bank 3` and open [the local mapping demo](http://127.0.0.1:19119/mapping-demo.html). Select the Pocket bank that matches the command. The bridge reads the active preset and that bank’s note assignments. Clicking **Disconnect USB** restores the original colors. Closing the tab also releases the connection and restores the colors after a short timeout. The demo’s parameters and take actions operate on sample data.

**PAD 16**, **PAD 12** and **PAD 8** open Stack, Fixtures and Parameters. Hold Shift for Author, Looks and Recorder on those same three pads.

The small Pocket guide below the inspector mirrors all 16 pad colors in physical order. Each cell shows one symbol or a short, bottom-aligned label. The full name appears in its tooltip and briefly beside the grid when pressed. The guide follows Shift and picker changes and disappears when the Pocket disconnects.

Press **Shift + PAD 16** to open Author. The demo uses Schéma's shared stack layout and cursor. PAD 14, 6, 9 and 11 move one grid cell up, down, left and right, including between branches. PAD 10 shows the block under the cursor. On a wide block, the highlighted column identifies the input. Hold **PAD 13** and press Up to insert before that input, or press the center to exchange the block. The picker takes over PAD 13–16 for Create, Modify, Combine and Other. PAD 12 opens subcategories. Use the next two rows to select a filter or directly insert a block. PAD 4 pages forward or backward with Shift. PAD 3 returns from the filter choices or closes the picker. Hold **PAD 5** and press the center to remove a block while keeping its inputs. **PAD 2** undoes an authoring edit and restores the cursor.

From Author, **PAD 7** opens Properties. Use left or right to choose one. Press the center to open Parameters with that property ready to assign, then tap a destination pad. **PAD 3** goes back to the same property, canceling a pending assignment or keeping a completed one. Dark pads are empty or unavailable. Mapped pads are violet, and a held mapping is mint. In the browser, tap the Edit or Remove pad once to latch it. The physical Pocket uses a hold. Record and Stop are available in Recorder mode, opened with **Shift + PAD 8**.

**Shift + PAD 12** opens Looks. Tap a saved slot to recall it or Shift-tap an empty slot to capture. For an occupied slot, repeat the Shift-tap to confirm replacement. A Stack preset can be previewed and applied to checked fixtures, with a destination layer and Tap policy. **Assign to pad** saves those destinations with the shortcut. **PAD 2** undoes the last Apply. The library and assignments persist locally in the demo browser.

`--feedback-json` publishes the legacy listener's desired 16 pad colors. The Windows USB demo uses the Pocket SK16 live editor protocol and restores its original RGB values. [Pocket user manual](https://manualf.oss-cn-hongkong.aliyuncs.com/manual/MIDI-KEYBOARD/SMC-PAD-POCKET.pdf) · [Community Pocket SK16 project](https://github.com/DRCRecoveryData/open-smc-pad-pocket)
