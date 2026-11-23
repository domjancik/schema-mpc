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

The pairing page also links to the **Touch editor**. It shows the nested block stack beside editable properties, with explicit controls for adding, wrapping, reordering, and removing blocks. Search the block library by name, enter a DMX address directly, and apply the draft from the same page.

## Use the experimental native inspector

On **Edit**, choose a fixture, block, and property. Select a catalog type for adding or wrapping. Use a value or patch address for the appropriate edit. Drag the **Edit** knob to choose the command, then press **Apply**. If **Apply** is still highlighted, select **Idle** before applying again. The prototype handles numeric and boolean properties and one or two dimmers. Studio supports deeper authoring through the project's graph commands.

The native **Edit** knob selects the command directly. Enter the actual DMX channel on the address keypad. Physical Q-Link control and native property-label refresh remain acceptance checks on the Key 37.

## Build and check

The source repository includes build instructions for the ARM plugin and relay, native checks, and the hardware verification screenshots.
