# Schema Session for Gen 1 Key 37

Schema Session is an experimental stereo VST2 insert for MPC firmware 3.10.1.12. Copy the entire `Schema Lab - VST - Schema Session` package into `VST2 Plugins` on the SD card. Enable Enhancements and External Plugin Support in Preferences, then reboot. Keep Schéma Lighting 0.3.0 available for existing projects.

## Set up the session

1. Add Schema Session as a track insert on each source track. Set the role to **Tap A** or **Tap B** and use each role once.
2. Add another instance, set to **Master**, on a track that receives live host callbacks. Select **Graph** to run the project fixture patch and stack. The default graph maps Tap A to DMX 1 and Tap B to DMX 2. Local insert audio is slot 0. Tap A is slot 1 and Tap B is slot 2.
3. Select the route and arm **Output**. The one-channel **Maximum**, **Tap A**, and **Tap B** modes use the same packet format as Schéma Lighting 0.3.0. **Graph** sends a complete universe frame and requires the included relay build for USB-DMX. The relay's established SSH setup is separate from the Studio connection.

The package targets Art-Net receiver `192.168.1.106` on port-address `31001`. To use a different receiver, edit the IPv4 address in the SD package's `Content/target.txt` before loading the insert. Keep port-address `31001` for this pilot's shared patch. For USB-DMX with a supported FT232R adapter, run `sh install-usb-dmx.sh install` on the MPC with the supplied relay and service unit in the same directory. After each full reboot, the established setup runs `sh install-usb-dmx.sh start` to restore the runtime service.

One active Master holds the meter receiver and output ownership. Taps publish short-lived levels on the MPC. A duplicate Tap role stays at zero until only one source remains. Both **Studio** and **Output** reopen disarmed.

## Use Studio from another device

Turn on Studio in the Master, then open the URL shown under **Studio address** from a trusted device on the same private network. The pairing page is at `http://<MPC LAN address>:18792/mpc`. The longest IPv4 addresses display without the `http://` prefix to fit the MPC's parameter display. Enter the displayed PIN. Open Studio to edit the draft, then return to the pairing page and choose **Apply Studio draft to MPC**. Project save stores the active graph and fixture patch in the Master VST state. Close Studio when finished. This pilot uses local HTTP and a temporary PIN.

## Use the experimental native inspector

On **Edit**, choose a fixture, block, and property. Select a catalog type for adding or wrapping. Use a value or patch address for the appropriate edit. Drag the **Edit** knob to choose the command, then press **Apply**. If **Apply** is still highlighted, select **Idle** before applying again. The prototype handles numeric and boolean properties and one or two dimmers. Studio supports deeper authoring through the project's graph commands.

On the Key 37, block names update when you turn the selection knob. The adjacent property label can still show the previous block's property until refreshed, and the edit command pop-up appears blank. The patch address keypad is zero-based in this build. Enter 0 for DMX address 1 and check the one-based value on the Edit page before applying. Use Studio for repeated block and property editing until the native labels are reliable. Physical Q-Link control remains an acceptance check.

## Build and check

The source repository includes build instructions for the ARM plugin and relay, native checks, and the hardware verification screenshots.
