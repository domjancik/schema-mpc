# Schéma Sound for MPC Key 37

Create and edit the graph from the native Stack tab. The starting patch is an oscillator into an ADSR. The bottom card feeds the instrument output, and cards above it feed its inputs. The screen follows the selected block and can pan a larger stack.

- Tap a card or use Q1 to select a block. Q2 selects a property and Q3 edits its value. Q4 scrolls the graph vertically.
- **Insert below** inserts a processor or combiner below the selected block. **Add input** attaches a source or a branch to a block with a free input. **Exchange** replaces a block while keeping compatible inputs.
- **Move branch** marks the selected branch. Select a destination and tap **Paste branch**. **Delete** removes a leaf or promotes a single input after confirmation. To remove a multi-input block, move or remove its inputs first.
- **Create** includes a playable Oscillator, a free or tempo-synced LFO, and a MIDI value source for velocity, channel pressure or a chosen CC. **Modify** includes Gain, Envelope and multi-mode Filter. **Combine** includes Add and Multiply.

Select Oscillator, choose **Insert below**, and pick **Combine → Multiply**. Select Multiply and choose **Add input → Create → LFO** to modulate the oscillator's amplitude. Use two Oscillators feeding Multiply for ring modulation, or feed them to Add for a layer. Both are sample-by-sample signal operations. Use Envelope below a combination to shape the entire branch. Set up to 16 blocks per instrument instance, with eight MIDI voices.

Audio and Schéma Session use the shared `stack_skin.py` renderer for the Detail and Overview grids, connector artwork, property ruler, category buttons and graph commands. **Zoom out** fits a wider and deeper section of the graph while keeping cards selectable.

**Live feedback** toggles the per-block peak meters and the selected-block scope. **Hide scope** leaves the meters on. The scope draws an 80-segment trace. Audio shows 10 ms with a rising zero-crossing trigger and a rolling fallback, while LFO and MIDI controls show 800 ms of rolling history. Each point averages its short sample window to reduce display aliasing.

The scope samples its display at up to 10 frames per second and sends at most 12 segments to the host at a time. Block meters and lighting exports keep their separate 50 ms updates. For a playback comparison, run the same passage with **Hide scope**, then with **Live feedback** off to isolate the two visual workloads.

Wave, Shape, Sync, Division, MIDI Source, Filter Mode and Macro Lane use the labeled enum ruler. Macros can drive continuous, integer, or enum properties. Discrete destinations round to a valid value, and their mapping endpoints display the corresponding option names. In the mapping editor, Q2 selects a macro on the eight-zone ruler, Q3 sets the value at 0%, and Q4 sets the value at 100%. Compact zoom fits six columns and seven rows. The Export strip reserves each slot for one block. A mint check marks the selected block's export, a dot marks a slot owned elsewhere, and an Out badge shows the assigned slot directly on each routed block. **Off** clears only the selected block's export.

## Local playback and editor diagnostics

In **Diag**, tap **Start timing log**, play or repeat the interaction, then tap **Stop timing log**. The plugin writes one summary per second to the local MPC application log. It records callback duration, callbacks longer than their buffer period, property-switch and edit latency, and scope publication latency. Counts are for the plugin instance. A callback exceeding its buffer period is a timing observation. It does not establish an ALSA underrun. The audio callback only records timing counters while diagnostics are enabled. The feedback thread writes the summaries. Diagnostics reset to off on project load.

```sh
journalctl -u acvs -b --no-pager | grep 'schema-audio timing'
```

Project state stores the graph and each block's settings. This prototype supports a single-output tree with up to four children per combiner. Sample playback, audio input processing, and shared branches are outside this build. The original fixed `Schema Audio` keeps its existing VST identity for previously saved projects.

## Upgrading from Schéma Audio Stack

Schéma Sound keeps the instrument’s VST ID and graph state format. Back up an existing project and its installed bundle before upgrading. Keep only one bundle with ID `ScAg` in the MPC plug-in search paths. Restart and open the project copy to confirm the new name and saved graph.

## Build and test

With the pinned SDK submodule, Python with Pillow and pyelftools, and Zig available, run from the repository root.

```powershell
python sdk/tools/build.py audio/stack --target arm32 --no-validate --zig zig
python audio/stack/skin.py "audio/stack/build/Schema Lab - VST - Schéma Sound"
python -c "import sys; sys.path.insert(0,'sdk/tools'); import validate as v; v.REQUIRED_PLUGIN_KEYS=tuple(k for k in v.REQUIRED_PLUGIN_KEYS if k!='file64'); sys.exit(v.validate(sys.argv[1],None,True))" "audio/stack/build/Schema Lab - VST - Schéma Sound"
zig c++ -std=c++17 -O2 -Isdk/framework audio/stack/graph_test.cpp -o audio/stack/build/graph-test.exe
./audio/stack/build/graph-test.exe
python sdk/tools/package.py audio/stack --out audio/stack/build
```

The integration test drives the same editor handles as the native skin, renders MIDI audio, and verifies that the authored graph recalls sample-identically through a VST chunk. The stock simulator's random-write test includes internal editor parameters whose values are recomputed from the recalled patch.

Copy the package folder into `VST2 Plugins` on the SD card. Enable External Plugin Support, restart the MPC if necessary, and select **Schéma Sound** in the instrument browser. The package targets Gen 1 ARM32 hardware with MPC OS 3.10.1 and external plugins enabled.
