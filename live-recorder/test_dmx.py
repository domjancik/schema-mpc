"""Synthetic ArtDmx fixtures only; no controller or lighting socket is used."""
import base64
import json
from pathlib import Path
import struct
import tempfile
import unittest

from dmx import RECORD_NAME, PROGRESS_NAME, record_frames, parse_art_dmx


def art_dmx(universe, channels, sequence=13, physical_port=2, version=14):
    return (b"Art-Net\0" + struct.pack("<H", 0x5000) + struct.pack(">H", version)
            + bytes((sequence, physical_port)) + struct.pack("<H", universe)
            + struct.pack(">H", len(channels)) + channels)


class ArtDmxTest(unittest.TestCase):
    def test_complete_frame_preserves_universe_and_channels(self):
        channels = bytes(range(256))*2
        parsed = parse_art_dmx(art_dmx(31001, channels))
        self.assertEqual((parsed.universe, parsed.sequence, parsed.physical_port),
                         (31001, 13, 2))
        self.assertEqual(parsed.channels, channels)

    def test_short_unsequenced_channel_pair(self):
        parsed = parse_art_dmx(art_dmx(0, b"\0\x93", sequence=0))
        self.assertEqual(parsed.sequence, 0)
        self.assertEqual(parsed.channels, b"\0\x93")

    def test_rejects_invalid_headers_lengths_and_port_addresses(self):
        packet = art_dmx(1, b"\x21\x57")
        for invalid in (
            b"Art-Net\0", bytes(530), packet[:8] + b"\x00\x20" + packet[10:],
            packet[:-1], packet + b"\x20", art_dmx(5, b"\x01"),
            art_dmx(0x8000, b"\x20\x21"), art_dmx(5, bytes(514)),
            art_dmx(5, b"\x20\x21", version=13),
        ):
            with self.subTest(packet=invalid[:22]):
                self.assertIsNone(parse_art_dmx(invalid))

    def test_records_arrival_order_and_source_rejections(self):
        with tempfile.TemporaryDirectory() as directory:
            folder = Path(directory)
            records = [
                (art_dmx(8, b"\x19\x4f"), ("127.0.0.2", 7020), 1700000000000000000),
                (b"invalid", ("127.0.0.1", 7022), 1700000000000000003),
                (art_dmx(7, b"\x00\x7f"), ("127.0.0.1", 7023), 1700000000000000006),
                (art_dmx(9, b"\x19\x4f"), ("127.0.0.1", 7024), 1700000000000000009),
            ]
            record_frames(folder, records, allowed_peer="127.0.0.1", capture="mirror")
            saved = [json.loads(line) for line in (folder/RECORD_NAME).read_text().splitlines()]
            self.assertEqual([row["universe"] for row in saved], [7, 9])
            self.assertEqual(saved[0]["time_ns"], 1700000000000000006)
            self.assertEqual(saved[0]["peer"], "127.0.0.1:7023")
            self.assertEqual(saved[0]["capture"], "mirror")
            self.assertEqual(base64.b64decode(saved[1]["channels_b64"]), b"\x19\x4f")
            summary = json.loads((folder/PROGRESS_NAME).read_text())
            self.assertEqual(summary["frames"], 2)
            self.assertEqual(summary["universes"], [7, 9])
            self.assertEqual(summary["bytes"], (folder/RECORD_NAME).stat().st_size)
            self.assertEqual(summary["last_frame"], 1700000000000000009 / 1e9)

    def test_refuses_to_replace_an_existing_take_track(self):
        with tempfile.TemporaryDirectory() as directory:
            folder = Path(directory)
            (folder/RECORD_NAME).write_text("existing")
            with self.assertRaises(FileExistsError):
                record_frames(folder, [], allowed_peer=None, capture="artnet")
            self.assertEqual((folder/RECORD_NAME).read_text(), "existing")


if __name__ == "__main__":
    unittest.main()
