# Schema Session for Gen 1 Key 37

Schema Session is an experimental stereo VST2 insert for MPC firmware 3.10.1.12. Copy the entire `Schema Lab - VST - Schema Session` package into `VST2 Plugins` on the SD card. Enable Enhancements and External Plugin Support in Preferences, then reboot. Keep Schéma Lighting 0.3.0 available for existing projects.

## Set up the session

1. Add Schema Session as a track insert on each source track. Turn **Role** to **Tap 1** through **Tap 8**, using each number once. Projects saved with Tap A and Tap B load as Tap 1 and Tap 2.
2. Add another instance set to **Master** on a track that receives live host callbacks. Select **Graph** to run the fixture patch and stack. The default graph maps Tap 1 to DMX 1 and Tap 2 to DMX 2. Local insert audio is slot 0. To use any of the eight taps in a graph, set the audio block's **Slot** to that tap number.
3. Select the route and arm **Output**. **Max** combines all eight tap slots. The direct **Tap 1** and **Tap 2** modes route a single input. **Graph** sends a complete universe frame and requires the included relay build for USB-DMX. The relay's established SSH setup is separate from the Studio connection.

The package targets Art-Net receiver `192.168.1.106` on port-address `31001`. To use a different receiver, edit the IPv4 address in the SD package's `Content/target.txt` before loading the insert. Keep port-address `31001` for this pilot's shared patch. For USB-DMX with a supported FT232R adapter, run `sh install-usb-dmx.sh install` on the MPC with the supplied relay and service unit in the same directory. After each full reboot, the established setup runs `sh install-usb-dmx.sh start` to restore the runtime service.

One active Master holds the meter receiver and output ownership. Taps publish short-lived levels on the MPC. A duplicate Tap role stays at zero until only one source remains. Both **Studio** and **Output** reopen disarmed.

## Use Studio from another device

Turn on Studio in the Master, then open the URL shown under **Studio address** from a trusted device on the same private network. The pairing page is at `http://<MPC LAN address>:18792/mpc`. The longest IPv4 addresses display without the `http://` prefix to fit the MPC's parameter display. Enter the displayed PIN. Open Studio to edit the draft, then return to the pairing page and choose **Apply Studio draft to MPC**. Project save stores the active graph and fixture patch in the Master VST state. Close Studio when finished. This pilot uses local HTTP and a temporary PIN.

## Edit on the Key 37

- **Blocks** shows the selected block and its neighbors. Use **Prev** and **Next** to step through the stack, or turn **Block** to jump. Choose a **Category** and **Block type**, then use **Add** to append an input or start an empty stack, or **Wrap** to put a block around the selection. **Up** and **Down** move a block among its siblings. **Delete** removes a block and follows the engine's rules for retaining its inputs.
- **Props** shows the selected block's current property and value. Choose a **Range** and use **New value** to set a numeric or boolean property. For boolean properties, use 0 or 1.
- **Patch** shows the current and proposed addresses for the selected dimmer. Set the three digits and tap **Set**. Use addresses 001–512 and give each dimmer a distinct address.

Save the MPC project to retain native edits. The native pages cover the first stack layer for one or two dimmers on universe 31001. Use Studio for additional layers, driver graphs, and property types such as colors and curves.

## Script project saves and loads

On Windows, use the connected MPC Remote Screen Viewer with Control on, scaling off, and the full 1280×800 frame visible. Start the Key 37 in Main Mode, keep the viewer in the foreground, and leave its Browser shortcut in the fourth position on the menu. Bookmark `[MPC-KEYS-37]/Projects` in slot 3. The script uses Python with Pillow, NumPy, OpenCV, and pywin32, and the Windows English OCR language pack.

```powershell
python multi/mpc_project.py save-copy schema-checkpoint
python multi/mpc_project.py load schema-checkpoint
python multi/mpc_project.py round-trip schema-new-test
```

Use a basename without `.xpj`. `save-copy` creates a new file. `round-trip` saves and reloads that copy in one command. Save current work first when running standalone `load`. The script verifies the filename before clicking Save or Load and verifies the project title back in Main Mode. It stops on an unexpected dialog, ambiguous browser search, or lost viewer focus, and never dismisses discard or overwrite confirmations. Use `--verify-ssh` for an independent SD file check, with `--host` and `--known-hosts` if needed.

On the Key 37, the viewer-only round trip saved `mpcaudit4.xpj` in 16.6 seconds and reloaded it in 14.2 seconds. [MPC viewer screenshot after reload](../docs/evidence/09-scripted-project-reload.png)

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
