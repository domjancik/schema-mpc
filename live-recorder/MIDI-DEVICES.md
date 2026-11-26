# MPC device MIDI in the live recorder

In the local recorder page, use **Record MPC MIDI devices (optional)** to choose from the detected devices. Everything starts unchecked. Use **Refresh devices** after connecting or disconnecting hardware. Choices carry over between takes until you change them or restart the recorder. The selection applies to starts from the page, the Recorder insert, MIDI or OSC.

Each take includes `midi-devices.jsonl` and `midi-devices.mid` when at least one profile is selected. The MIDI export splits channel messages by device, direction, USB virtual cable where applicable, and MIDI channel. SysEx has its own track and realtime messages remain in the JSONL. Each JSONL record has its position on the take clock, the desktop receipt time, and the raw source timestamp. Source timestamp clock domains depend on the capture method.

The USB profile reads USB MIDI 1.0 transfers passively. It records device-to-MPC data completions and MPC-to-device submissions. A submission does not establish that the device accepted a message. The helper filters by USB device and endpoints on the Key 37 before sending data to the recorder. USB profile selection follows the physical port and VID:PID. Use a different profile when moving to another jack.

The ALSA profile subscribes to shareable named sequencer sources. Use `U` for the device's outgoing stream. Use `D` only if the host provides a separate readable source carrying the return stream. Akai's private return ports lack the ALSA subscription permission. The Key 37 Pocket Bluetooth profile currently captures device-to-MPC traffic only. These capture methods leave the MPC routing in place.

## Set up profiles

Build `midi_device_tap.cpp` for the Key 37 and install it as an executable on the MPC SD volume. The recorder reads the device inventory over pinned SSH and launches the tap only for selected devices during a take. Supply the connection file using `recorder.py --midi-devices-config PATH`, or save it as `midi-devices.json` next to `recall.ps1`. The `known_hosts` path is relative to that file unless given as an absolute path. Add an optional `devices` array for custom capture profiles, such as an ALSA return source exported by a separate service.

```json
{
  "host": "192.0.2.37",
  "host_key_alias": "key37",
  "known_hosts": "mpc-midi-known-hosts",
  "helper": "/media/MPC-KEYS-37/.schema-tools/schema-midi-device-tap"
}
```
