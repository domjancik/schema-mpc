# Schéma on MPC Key 37 — implementation and test milestones

Target the Gen 1 Key 37 on the verified MPC OS 3.10.1.12 build. Keep Audio Stack as an instrument and Session as an insert. Share the Stack editor, property mappings, and signal definitions. Audio Stack retains its C++ renderer, and Session owns fixture output.

Baseline is commit `fe7e35a`. The temporary ALSA probe proved track → Schéma → Hype, velocity → CC 74 → cutoff, XPJ reload with ports still live, and hardware and MMC Stop. Session already has eight fixed automation lanes and a Macro source. Audio Stack has a selected-node scope and a C++ graph. The MPC's public plugin interface delivers routed MIDI to instruments and discards VST MIDI output. The live ALSA inventory exposed hardware and virtual ports and showed no per-track ports.

Reference code includes [Audio Stack](../audio/stack/src/SchemaAudioStack.cpp), [the Audio graph](../audio/stack/src/AudioStack.h), [Session](../multi/plugin/src/Session.cpp), [the Session editor](../multi/worker/src/editor.rs), [the shared skin](../stack_skin.py), and [the MIDI probe](../multi/midi_roundtrip_probe.c). [Key 37 test notes](../docs/key37-stack-touch.md) give the baseline evidence and MMC commands.

## Order and dependencies

- **Start independently** with 1 (MIDI port recall), 2 (Session macro assignment), and 7a (pad input feasibility). Give the Key 37 to one test at a time.
- **2 → 3** brings the same macro workflow to Audio Stack.
- **4** can start independently. Coordinate its Audio Stack changes with 3 before merging.
- **1 + 2 → 5** brings the MIDI path and shared range editor into Schéma. **5 → 6** is enough to start with a Session audio tap. **4 + 5** enables the same patches from named Audio Stack taps.
- **7a → 7b** gates pad LED work on a supported, repeatable feedback path.

Use one Git change per milestone, with 7a and 7b separate if both proceed. Review and test locally on this branch. The current repository has no Git remote configured. Give each milestone a saved XPJ test copy and record exact firmware and plugin versions alongside the results. Keep existing VST identities and automation parameter IDs stable. Keep the previous SD packages and untouched XPJs available so a failed device build can be rolled back independently of project changes. For audiovisual evidence, use the official MPC viewer, verify Share Audio before recording, then check that the exported clip contains audible MPC audio. Keep dated originals and give short clips descriptive filenames.

## Local verification entry points

- Session worker tests use `cargo test --locked --manifest-path multi/worker/Cargo.toml --target-dir .build/rust` with the pinned engine patch applied. The [Session build script](../multi/Build-Key37.ps1) builds and validates the Gen 1 package.
- Audio Stack graph tests compile with `zig c++ -std=c++17 -O2 -UNDEBUG -Isdk/framework audio/stack/graph_test.cpp -o audio/stack/build/graph-test.exe` from the repository root. The [Audio Stack package instructions](../audio/stack/README.md) cover the ARM32 build, and [the audio benchmark](../audio/bench/bench.cpp) provides the reference workload.
- Use the [project save and reload tools](../multi/README.md#script-project-saves-and-loads) for repeated runs. Use an offline XPJ copy for repeatable test input and the actual MPC save path for a persistence test.

## 1. Project-controlled MIDI ports and cold recall

**Question.** Can a saved project restart the proven MIDI route without an SSH helper or fixed ALSA client numbers?

Build a small ALSA I/O component around the behavior in `multi/midi_roundtrip_probe.c`. Have Session start and stop it when the project enables MIDI I/O. Publish a named input and output pair, resolve ALSA addresses at runtime, and report readiness, route conflicts, and disconnection in the plugin. Start with one explicitly enabled Session Master per MPC project. In a copy of `schemamidiverified.xpj`, add or designate that Master, turn MIDI I/O on, and save it with the test route enabled. Use the probe's fixed +12 semitone and velocity-to-CC 74 mapping as a test mode, so this milestone can pass before editable MIDI blocks exist. Use the existing Session worker or a worker owned by the plugin. Keep ALSA and discovery work outside audio callbacks. Save the configuration by port name. Test whether MPC reconnects when the named port appears after the XPJ opens, and surface a rebind action if it retains a stale ID.

- **Local checks** cover late discovery, duplicate names, address changes, shutdown with held notes, and failure mid-start. Keep the existing probe as the known-good comparison.
- **Key 37 gate** reopens the MIDI 001 → Schéma → Hype test after a full reboot with the temporary SSH probe stopped. Force a different ALSA client ID in a separate run. Verify live notes, CC 74, the existing MIDI Learn target, 0 held notes after both hardware and MMC Stop, and one owner when a second Session instance is open.
- **If recall fails**, identify whether MPC retains the old numeric ID or opens by name. Keep the explicit rebind step visible and treat cold recall as unfinished. The standalone probe remains enough for subsequent development tests.

## 2. Assign, edit, and clear a macro in Session

**Question.** Can someone make a usable mapping on the Stack page in a few touches, without building a visible driver graph?

Use Session's existing eight host lanes and property drivers. The lanes are local to an instance. After milestones 3 and 4, test an opt-in shared macro source once. One automation lane should drive a filter and light intensity through different destination ranges. Keep a driven property in the inspector, showing its macro and effective value. Add **Assign macro**, **At 0%**, **At 100%**, and **Clear**. Use the current property ruler and numeric entry, with Q2 choosing the endpoint and Q3 editing it. Support reversed bounds and one macro driving several properties. Clearing holds the current effective value as the manual value, with an undo for that clear. Confirm before replacing an advanced driver with a simple macro assignment. Add editable lane labels and a target list on the shared Macros page. Keep the host automation IDs stable when the labels change.

- **Local checks** run the Rust worker suite and regenerate the Session ARM32 skin. Check range endpoints and reversal, clearing at an intermediate value, undo, branch move, exchange with compatible properties, deletion, and old XPJs. Test mapping edits against Studio when both editors are open.
- **Key 37 gate** assigns Macro 2 to two continuous properties with opposite ranges, records it in MPC Write, sees both properties follow in Read, clears one without a jump, undoes, and reloads. Capture the Stack and Macros views with the mapped values visible. Verify the other target remains assigned.
- Keep native advanced driver edits in Studio initially. Keep the existing Macro source available for graph composition.

## 3. Bring macros to Audio Stack

**Question.** Can the same controls drive Audio Stack without audible stepping or adding work to the audio callback?

Reuse the macro interaction and skin from milestone 2. Add eight stable host automation parameters and a Macro source block. Persist Audio mappings by block and property identity, with a migration for existing graph chunks. Compile the assignments into the C++ render plan. Keep macro updates bounded and smooth the effective parameters in the renderer where needed.

- **Local checks** extend `audio/stack/graph_test.cpp` for automation, range endpoints, clearing, undo, and recall. Check slot reuse, branch moves, and exchange. Compare the existing audio benchmark before and after using the same graph, voice count, and buffer size. Check that audio processing adds no allocation or blocking.
- **Key 37 gate** maps a lane to filter cutoff and a second parameter, records a Q-Link movement in Write, replays it in Read while another block is selected, then reloads and repeats. Check smooth transitions through editing and clearing during sustained notes. Record this demo with audio.

## 4. Name an Audio Stack signal and use it in Session

**Question.** Can a signal from inside a sound graph drive lighting independently of the selected block and scope?

Start with a named scalar export from a selected Audio Stack node. Offer Peak or RMS for an audio signal and the native scalar for a control signal. A shared, bounded signal channel publishes values from Audio Stack even with the scope off. Session reads a named source in its lighting stack and keeps ownership of the physical output. Use a stable source ID behind its display name. Show a missing or stale source in the inspector and fall back to the patch's configured default. Publish a bounded summary instead of transferring audio buffers across instances.

- **Local checks** cover discovery, source deletion, duplicate names, project switches, stale sources, and duplicate instances. Confirm that changing the selected block leaves the publication unchanged.
- **Key 37 gate** exposes two points in one instrument graph. Route them to one dimmer each or test each against the same channel in separate runs. Compare the signals, verify that changing upstream gain affects the intended tap, and confirm save/reload with Scope off. Measure timing from a timestamped source event to Art-Net. Measure packet to fixture when the fixture and sensor are available. Compare CPU and audio stability against the same patch with publication off.

## 5. Add native MIDI input, processing, and output blocks

**Question.** Can a user build the proven note and CC route from blocks and use it for both another MPC instrument and external gear?

Build on milestone 1 for the device I/O and milestone 2 for the range editor. Expose MIDI input by hardware port/channel or explicit named MPC route. Keep notes as events with paired on/off handling. Start with channel filtering, note transposition, and a CC source and output. Add note velocity as a value source so the project can express velocity → range → CC 74 as blocks. A destination specifies port and channel. Reuse the macro range control for mapping a value to CC. Keep input and output ports distinct. Release held notes on Stop, route removal, and project switch. For a route fed by a host instrument, use the host transport when available. For an external live source, preserve held-note behavior when a sequencer is idle.

- **Local checks** cover note-on with velocity zero, repeated and overlapping notes, rejected transposition at the range bounds, channel filtering, CC deduplication, and destination disconnect. Validate filter, transpose and CC in the same chain.
- **Key 37 gate** reconstructs MIDI 001 → +12 → Hype and velocity → CC 74 inside the editor. Save/reload and test Stop while holding two notes. Test two MPC tracks on the same MIDI channel with distinct named routes, then with both sent to one port. Verify that distinct routes stay isolated and document that a merged MIDI stream carries no original track identity. Verify DIN channel and CC with an external receiver or MIDI interface. With no receiver, track the DIN test separately from the on-board and USB gates.

## 6. Audio-driven MIDI

**Question.** Can audio drive another instrument without spurious notes or excessive CC traffic?

Start with the existing Session audio tap after milestone 5. Repeat with a named Audio Stack tap once milestone 4 lands. First patch Peak/RMS through a range and smoothing into a MIDI CC destination. Then add a gate-to-note block with threshold, hysteresis, explicit note duration or gate release, and destination note-off cleanup. Use a fixed pitch initially. Measure the behavior before considering pitch detection.

- **Local checks** cover silence, steady tones, noisy crossings, maximum update cadence, and Stop/disconnect cleanup. A steady signal with an unchanged quantized value emits no duplicate CCs.
- **Key 37 gate** drives Hype Cutoff from an audio source, then uses an audio test signal with known threshold crossings and silent intervals. Require one matched note-on/off pair per crossing, zero notes in silence, and a measured CC rate within the configured cap. Verify save/reload, no held notes after Stop, and measure CC cadence and event timing. Record the input and result with sound.

## 7. Use the pads for Stack editing and test LED feedback separately

**7a — pad input.** Test whether the native Pads port or an explicitly routed control track can feed the processor while Stack remains in focus. Use the silent instrument route from the earlier design only if the native port path lacks the required events or consumes musical pads. Map pads to visible blocks and to catalog entries when Add is open. Make the edit mode explicit, and use the same selection and add commands as touch and Q-Links.

- **Key 37 gate** keeps the Stack editor open while changing block selection, category, and inserted block from pads. Verify that leaving the mode restores ordinary pad playing, and that playing or reopening a project cannot accidentally edit a graph.
- Verify Audio Stack and Session selection independently. Test both native note input and the focus change from the editor to a playing track.

**7b — LED feasibility.** Check documented ways to send pad feedback, including an external controller. The normal VST MIDI output path is unavailable on this firmware. Do one select/clear/color test on one LED, then check mode exit and project switching before designing a full palette. Ship card and pad selection with touchscreen feedback when the native LED path remains unproven. Keep use of an external controller explicit.
