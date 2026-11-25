import math
import unittest

from receive_pcm import BLOCK, Packet, Reorder, decode


class TransportTest(unittest.TestCase):
    def test_binary_header_and_stereo_payload(self):
        packet = Packet(7, 0, 48000, ((0.5, -0.75) * BLOCK))
        raw = packet.encode()
        self.assertEqual(len(raw), 1048)
        self.assertEqual(raw[:8], b"SCP1\x07\x00\x00\x00")
        self.assertEqual(decode(raw), packet)
        with self.assertRaises(ValueError):
            decode(raw[:-1])
        with self.assertRaises(ValueError):
            decode(Packet(7, 0, 48000, (math.nan,) * (2 * BLOCK)).encode())

    def test_reordering_gap_and_stream_restart(self):
        new = lambda frame, epoch=7: Packet(epoch, frame, 48000, (0.0,) * (2 * BLOCK))
        output = Reorder(wait_blocks=2)
        self.assertEqual(output.feed(new(0)), [new(0)])
        self.assertEqual(output.feed(new(2 * BLOCK)), [])
        self.assertEqual(output.feed(new(BLOCK)), [new(BLOCK), new(2 * BLOCK)])
        self.assertEqual(output.feed(new(2 * BLOCK)), [])
        self.assertEqual(output.feed(new(5 * BLOCK)), [])
        self.assertEqual(output.feed(new(6 * BLOCK)), [new(3 * BLOCK), new(4 * BLOCK), new(5 * BLOCK), new(6 * BLOCK)])
        self.assertEqual(output.missing, 2)
        self.assertEqual(output.feed(new(0, 8)), [new(0, 8)])
        self.assertEqual(output.feed(new(7 * BLOCK)), [])
        self.assertEqual(output.restarts, 1)
