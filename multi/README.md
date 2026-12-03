# Schéma Session for MPC

Schéma Session is a stereo VST2 insert for standalone MPC. The hardware pilot uses a Gen 1 Key 37 on firmware 3.10.1.12. Copy the entire `Schema Lab - VST - Schéma Session` package into `VST2 Plugins` on the SD card. Enable Enhancements and External Plugin Support in Preferences, then reboot. Keep Schéma Lighting 0.3.0 available for existing projects.

## Set up the session

1. Add Schema Session as a track insert on each source track. Turn **Role** to **Tap 1** through **Tap 8**, using each number once. Projects saved with Tap A and Tap B load as Tap 1 and Tap 2.
2. Add another instance set to **Master** on a track that receives live host callbacks. New instances use **Graph** and start with one standard dimmer at DMX channel 1. Its **Peak Power** block uses slot 0 for local insert audio. To use any of the eight taps, set the block's **Slot** to that tap number.
3. Select the route and arm **Output**. **Max** combines all eight tap slots. The direct **Tap 1** and **Tap 2** modes route a single input. **Graph** sends a complete universe frame, including the fixture patch and colors.

The SD package defaults to Art-Net receiver `192.168.1.106` on port-address `31001`, UDP port 6454. Change the destination from **Patch** on the Master. Existing projects use the SD package's `Content/target.txt` until you apply a project IP.

For USB-DMX, connect one supported FT232R adapter. On the Master’s **Session** page, choose **USB-DMX**, select **Graph**, and set **Output** to **On**. Start playback if **USB-DMX status** says **Waiting for live audio**. Schéma opens the adapter directly and retries if it is unplugged. This also works after an MPC reboot. **Output → Off** sends a dark frame and releases the direct connection. An older relay that is already running can still carry the output until the next reboot.

USB-DMX sends from a separate worker at roughly 30 frames per second. It repeats the last evaluated frame through short editor stalls and sends black if the graph stops updating for half a second. Brief audio callback gaps can be bridged for up to 220 ms. Output Off, a reported transport stop, or a known offline render releases direct output after a dark frame.

One active Master holds the meter receiver and output ownership. Taps publish short-lived levels on the MPC. A duplicate Tap role stays at zero until only one source remains. Both **Studio** and **Output** reopen disarmed.

## Use Studio from another device

Turn on Studio in the Master, then open the URL shown under **Studio address** from a trusted device on the same private network. The pairing page is at `http://<MPC LAN address>:18792/mpc`. The longest IPv4 addresses display without the `http://` prefix to fit the MPC's parameter display. Enter the displayed PIN. Open Studio to edit the draft, then return to the pairing page and choose **Apply Studio draft to MPC**. Project save stores the active graph and fixture patch in the Master VST state. Close Studio when finished. This pilot uses local HTTP and a temporary PIN.

## Edit on the Key 37

- In **Stack**, tap **Zoom out** for the four-by-five Overview and again for the six-by-seven Compact grid. Compact keeps block titles above the feedback meters. Tap **Zoom in** to return to Detail and see per-card property values. All three views follow the selected block and keep the inspector available. The outlines at the viewport edges show the visible ends of cards that continue out of view.
- In **Stack**, tap the current fixture name to choose any fixture in the project. Selecting a row opens that fixture’s graph in Stack.
- In the **Stack** block picker, choose a category and tap **Subcategory** to narrow the list. **All** shows every block in that category. The filter is available when adding, inserting, or exchanging a block.
- In the **Stack** inspector, select a color property and tap **Edit color**. Pick a swatch or adjust Red, Green, Blue, and Alpha, then tap **Apply color**. The hex display shows the exact value. For color output, patch a compatible RGB, RGBW, or custom fixture.
- Inside **Color**, enable **Dim by incoming value** and connect an audio or value block as its input. An input of 0 makes the color black and 1 gives full color. **Multiply** also accepts a scalar alongside a color, or two color branches.
- **Running Map** tracks the input minimum and maximum over **Duration** (2 seconds by default) and maps that window to the output **Minimum** and **Maximum** (0 and 1 by default). Set **Filter Time** to 0 for immediate normalization. A flat input window maps to **Minimum**.
- **Blocks** shows the selected block and its neighbors. Use **Prev** and **Next** to step through the stack, or turn **Block** to jump. Choose a **Category** and **Block type**, then use **Add** to append an input or start an empty stack, or **Wrap** to put a block around the selection. **Up** and **Down** move a block among its siblings. **Delete** removes a block and follows the engine's rules for retaining its inputs.
- **Props** shows the selected block's current property and value. Choose a **Range** and use **New value** to set a numeric or boolean property. For boolean properties, use 0 or 1.
- **Scene** shows up to eight fixtures and a first-pixel graph preview. Tap a marker or fixture row, or turn Q1. Drag a fixture marker to preview a new cell and lift to apply the position. For two-tap placement, tap **Move fixture on stage** and tap the new grid cell. To nudge the position instead, Q2 chooses the axis and Q3 changes its position, then **Apply position** commits. Q4 switches between Fit and 2×. **Add fixture** creates a dimmer at the first free address with its own tap stack. Scene coordinates save with the project.
- **Patch** shows all 512 addresses in universe 31001. Mint marks occupied channels and gold marks the selected draft footprint. Select a fixture, then tap **Model** for the complete list of built-in and project models. Tap the number for **Pixels** or **DMX start** to open the Schéma keypad. Use **−** and **+** or Q3 and Q4 for single-step changes. Drag the adjacent strip to cover a larger range. Tap **Apply patch** to commit or **Revert draft** to reload the saved settings. Each Dimmer, RGB, or RGBW pixel uses one, three, or four consecutive channels. Schéma rejects overlap and out-of-range footprints before updating outputs. The Scene, Patch and Stack tabs follow the same fixture selection. Scene and Patch highlight the selected fixture’s entire row.
- In **Patch**, tap **DMX levels** to see the selected fixture’s address page at 2 Hz. It shows the output frame when the Master is sending and a labeled graph preview while output is inactive. **Prev** and **Next** page through all 512 channels in groups of 64. **Patch map** returns to occupancy. **Art-Net destination** is shared by the whole Session.
- In **Patch**, select a fixture and tap **Delete fixture**, then confirm its name. This removes its patch and stacks. A Session keeps at least one fixture.
- For multiple live fixtures, set **Session → Source → Graph**, then arm **Output** on the Master. **Max**, **Tap 1** and **Tap 2** provide the original single-channel bench routes. Scene's preview shows the graph even when physical output is off, with the Stack's **Live feedback** switch controlling animation.
- In the Session **Stack**, the first Q-Link column assigns Q1 to Block, Q2 to Property, Q3 to Value, and Q4 to Input slot. The Session Program-mode defaults use the same column so switching modes preserves those four assignments.
- On **Copycat** or **Fixture Reference**, select the **Fixture** property, then choose a patched fixture by name with the value ruler or Q3. **None** clears that block’s reference. For Copycat, set **Layer** to **0** to copy the first layer edited by the native Stack. Save the MPC project to retain the fixture assignment.
- In either Stack editor, tap **Move branch**, select a destination parent, choose the highlighted ordered seam with Q4 or **Next slot**, then tap **Place at seam**. A folded destination appends inside. **Undo move** is available until another graph edit. **Cancel move** clears the selection without altering the graph.
- On the same page, tap any of the four **IP** numbers to enter an exact octet, then tap **Apply Art-Net IP**. The **Art-Net IP** readout shows the destination in use. **Use SD IP** returns the project to the package default. These controls apply to the Art-Net route.
- In **Patch**, **New model** copies the selected model into a project model, while **Edit model** edits a selected custom model or copies a built-in. The editor lists channels vertically in wire order. The mint outline marks the selected channel. Step through its function choices or drag its range and constant controls. You can add, remove, and reorder channels. **Save model** validates the full patch and selects the saved model in the current fixture’s draft. **Apply patch** assigns it to that fixture. Each pixel repeats the model’s full footprint. New copies receive a generated name. Use Studio to set arbitrary model names and named channel keys.

Save the MPC project to retain the patch and Art-Net IP. The native pages cover the first stack layer for one or two fixtures on universe 31001. Use Studio for additional layers, driver graphs, and property types such as colors and curves.

## Desktop OSC spike

Session 0.1.53 can send Tap 1 peak and Macro 1 to an opt-in LAN destination. Put a single line `<desktop IPv4> 19101` in the Session package’s `Content/osc-spike.txt`, then restart the app. Remove the file and restart to switch the sender off. Local lighting output can stay Off. On the Session Master’s Macros tab, Q1 changes Macro 1.

Use a disposable desktop project. The bridge maps the first OSC signal to that project’s one dimmer and maps Q1 to the **Maximum** of **Map output range**. Its Minimum is zero, so Maximum scales the dimmer linearly. Each gain edit calls the desktop’s live, revision-checked command endpoint. The bridge only accepts the configured sender and these two OSC addresses.

```powershell
schema-rs init --project ./osc-spike
python multi/remote_osc_spike.py --configure ./osc-spike --peer <MPC-IPv4>
schema-rs serve --project ./osc-spike --bind 127.0.0.1:19104 --osc 127.0.0.1:19100 --artnet 127.0.0.1:19102
python multi/remote_osc_spike.py --listen <desktop-IPv4> --peer <MPC-IPv4>
```

Run the server and bridge in separate terminals. Open `http://127.0.0.1:19104/app` from the desktop. The Art-Net destination is loopback for capture. A brief brownout test can drop the incoming OSC using the bridge’s `--pause-file` option. With the bridge running, Tap 1 expires after 250 ms without packets. The sender repeats the current gain twice a second, which lets the latest knob value reach the desktop after reconnect.

## Script project saves and loads

On Windows, use the connected MPC Remote Screen Viewer with Control on, scaling off, and the full 1280×800 frame visible. Start the Key 37 in Main Mode, keep the viewer in the foreground, and leave its Browser shortcut in the fourth position on the menu. Bookmark `[MPC-KEYS-37]/Projects` in slot 3. The script uses Python with Pillow, NumPy, OpenCV, and pywin32, and the Windows English OCR language pack.

```powershell
python multi/mpc_project.py save-copy schema-checkpoint
python multi/mpc_project.py load schema-checkpoint
python multi/mpc_project.py round-trip schema-new-test
```

Use a basename without `.xpj`. `save-copy` creates a new file. `round-trip` saves and reloads that copy in one command. Save current work first when running standalone `load`. The script verifies the filename before clicking Save or Load and verifies the project title back in Main Mode. It stops on an unexpected dialog, ambiguous browser search, or lost viewer focus, and never dismisses discard or overwrite confirmations. Use `--verify-ssh` for an independent SD file check, with `--host` and `--known-hosts` if needed.

On the Key 37, the viewer-only round trip saved `mpcaudit4.xpj` in 16.6 seconds and reloaded it in 14.2 seconds. [MPC viewer screenshot after reload](../docs/evidence/09-scripted-project-reload.png)

Use `python multi/mpc_project.py load schema-checkpoint --native-restart --host MPC_HOST --known-hosts KNOWN_HOSTS` to open a saved SD fixture over SSH when screen control is unavailable. It restarts the MPC app through the stock launcher and verifies the new project path. Save the current project before running it. For an absolute path on a different drive, use `multi/mpc_native_load.py` directly. The public skill also includes the standalone loader. [MPC development skills](https://github.com/domjancik/mpc-dev-skills)

## Edit Schéma test projects offline

Copy the source XPJ and its `<name>_[ProjectData]` folder to your working directory. The tool targets the Key 37 3.10.1.12 format and requires one Schéma Session Master. It replaces the Master's graph, can set its selected block, and preserves other plugin states and the asset folder. The destination must be a new project name.

```powershell
python multi/xpj_session.py source.xpj export-graph > graph.json
python multi/xpj_session.py source.xpj replace-graph graph.json gridcheck.xpj --select-block 2
```

Copy the new project and its companion folder to the SD card, then use the scripted load or open it on the MPC. Use the native Save workflow when it is part of the test.

## Build and check

The source repository includes build instructions for the ARM plugin and relay, native checks, and the hardware verification screenshots.

The 0.1.5 smoke test loaded the SD card's ARM plugin on the Key 37 and exercised the VST parameters for wrapping, browsing, setting a property, adding an input, reordering siblings, and patching DMX 17. A fresh plugin instance restored the edited graph and address from the VST chunk with output and Studio disarmed. Touch gestures, Q-Links, and the screen layout still need a viewer pass after the MPC reloads the package.

## Prepare the pinned engine for development

Initialize the Git submodules and run `./multi/Prepare-Engine.ps1` before testing the worker directly with Cargo. The Key 37 build script applies the same checked-in engine patch automatically and accepts an already applied copy.
