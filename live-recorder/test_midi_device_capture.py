import json
from pathlib import Path
import tempfile
import unittest

from midi_archive import MidiArchive
from midi_device_capture import UsbMidi, directions, endpoint_address, parse_tap_record, resolve_usb
import midi_device_capture
from recorder import Recorder


class MidiDeviceTest(unittest.TestCase):
    def test_usb_cable_and_sysex_fragments(self):
        midi = UsbMidi()
        self.assertEqual(list(midi.feed("D", bytes.fromhex("19 90 30 40 15 F8 00 00"))),
                         [(1, bytes.fromhex("90 30 40")), (1, b"\xf8")])
        self.assertEqual(list(midi.feed("U", bytes.fromhex("04 F0 01 02"))), [])
        self.assertEqual(list(midi.feed("D", bytes.fromhex("07 03 04 F7"))), [])
        self.assertEqual(list(midi.feed("U", bytes.fromhex("06 03 F7 00"))),
                         [(0, bytes.fromhex("F0 01 02 03 F7"))])

    def test_direction_and_record_validation(self):
        self.assertEqual(directions["U"], "Device to MPC")
        self.assertEqual(directions["D"], "MPC to device")
        self.assertEqual(parse_tap_record(b"D\t10000\t09b01317\n"), ("D", 10000, b"\x09\xb0\x13\x17"))
        with self.assertRaises(ValueError):
            parse_tap_record(b"X\t10000\tf8\n")

    def test_resolves_shareable_alsa_source_by_name(self):
        def inventory(client):
            return (f'Client {client} : "Pocket" [User]\n'
                    '  Port 0 : "BT MIDI" (RWe-)\n'
                    '  Port 1 : "Private" (r-e-)\n')

        for client in (130, 134):
            self.assertEqual(endpoint_address(inventory(client), "Pocket / BT MIDI"), f"{client}:0")
        with self.assertRaises(ValueError):
            endpoint_address(inventory(130), "Pocket / Private")

    def test_resolves_exactly_one_usb_endpoint_per_direction(self):
        self.assertEqual(resolve_usb(["81", "02", "2", "4"]), ["2", "4", "81", "02"])
        with self.assertRaises(ValueError):
            resolve_usb(["81", "2", "4"])

    def test_separate_export_keeps_each_direction_and_sysex(self):
        with tempfile.TemporaryDirectory() as temporary:
            folder = Path(temporary)
            archive = MidiArchive(folder, 0, stem="midi-devices")
            archive.capture_bytes("MiniLab / Device to MPC", b"\x90\x30\x40", 1_000, source_us=9)
            archive.capture_bytes("MiniLab / MPC to device", b"\xf0\x7e\xf7", 2_000)
            archive.close()
            events = [json.loads(line) for line in (folder/"midi-devices.jsonl").read_text().splitlines()]
            smf = (folder/"midi-devices.mid").read_bytes()
            self.assertEqual(events[0]["source_us"], 9)
            self.assertEqual(smf.count(b"MTrk"), 3)
            self.assertIn(b"MiniLab / Device to MPC", smf)
            self.assertIn(b"MiniLab / MPC to device", smf)
            self.assertIn(b"\xf0\x02\x7e\xf7", smf)

    def test_selects_only_requested_devices_between_takes(self):
        with tempfile.TemporaryDirectory() as temporary:
            folder = Path(temporary)
            config = folder/"devices.json"
            config.write_text(json.dumps({"devices": [
                {"name": "USB", "transport": "usb", "path": "2-1", "id": "1234:abcd", "enabled": True},
                {"name": "BT", "transport": "alsa", "U": "Pad / MIDI"}
            ]}))
            recorder = Recorder(folder, None, None, midi_devices_config=config)
            self.assertEqual(recorder.midi_device_indices, set())
            self.assertEqual(recorder.select_midi_device(1, True), 200)
            self.assertEqual(recorder.select_midi_device(0, False), 200)
            self.assertEqual(recorder.select_midi_device(2, True), 404)
            recorder.folder = folder
            recorder.take_start_ns = 1
            option, selected = recorder.source_command("midi-devices")[-2:]
            self.assertEqual(option, "--device-profile")
            self.assertEqual(json.loads(selected)["U"], "Pad / MIDI")
            recorder.started = 1
            self.assertEqual(recorder.select_midi_device(0, True), 409)

    def test_discovery_lists_usb_and_readable_alsa_without_duplicates(self):
        inventory = ('USB\t2-1.3\t1234:abcd\tKeyboard X\t81 02\n'
                     'ALSA_CARD\t1\t2-1.3\n'
                     'Client 20 : "Keyboard X" [Kernel Legacy]\n'
                     '  Port 0 : "Keys" (RWeX) [In/Out]\n'
                     'Client 133 : "Pad Y" [User Legacy]\n'
                     '  Port 0 : "Bluetooth MIDI" (RWe-) [In/Out]\n'
                     '  Port 1 : "Private" (r-e-) [In]\n')
        devices = midi_device_capture.discovered_devices(inventory)
        self.assertEqual([(d["transport"], d["name"]) for d in devices],
                         [("usb", "Keyboard X (USB 2-1.3)"), ("alsa", "Pad Y / Bluetooth MIDI")])

    def test_unplugged_device_cannot_redirect_selection(self):
        with tempfile.TemporaryDirectory() as temporary:
            recorder = Recorder(Path(temporary), None, None)
            first = {"name": "Keys", "transport": "alsa", "U": "Keys / MIDI"}
            second = {"name": "Pads", "transport": "alsa", "U": "Pads / MIDI"}
            recorder.set_midi_devices([first])
            self.assertEqual(recorder.select_midi_device(0, True), 200)
            recorder.set_midi_devices([second])
            self.assertEqual(recorder.midi_device_indices, set())
            self.assertEqual(recorder.select_midi_device(0, True), 404)
            self.assertEqual(recorder.midi_devices[1], second)


if __name__ == "__main__":
    unittest.main()
