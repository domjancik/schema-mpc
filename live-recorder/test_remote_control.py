"""Recorder network protocol tests without opening any recording devices."""
import queue
import struct
import tempfile
from pathlib import Path
import unittest

from remote_control import RecorderRemote, REQUEST, REPLY


class RecorderStub:
    def __init__(self, root):
        self.folder = root

    def status(self):
        return {"recording": True, "saving": False, "seconds": 4.5, "marks": 2, "sources": [
            {"id": "zoom", "state": "Recording", "progress": {"peak": .72}},
            {"id": "mpc", "state": "Recording", "progress": {}},
        ]}


class RemoteTests(unittest.TestCase):
    def test_authentication_and_duplicate_marker(self):
        with tempfile.TemporaryDirectory() as root:
            commands = queue.Queue()
            token = bytes(range(16))
            remote = RecorderRemote(RecorderStub(Path(root)), commands, token, {"192.168.1.245"})
            peer = ("192.168.1.245", 9999)
            packet = REQUEST.pack(b"SRQ1", 3, 0, 7, token)
            self.assertIsNone(remote.reply(packet, ("127.0.0.1", 9999)))
            self.assertIsNone(remote.reply(packet[:-1] + b"\xff", peer))
            self.assertEqual(REPLY.unpack_from(remote.reply(packet, peer)), (b"SRS1", 3, 0, 7))
            remote.reply(packet, peer)
            self.assertEqual(commands.get_nowait(), "mark")
            self.assertTrue(commands.empty())

    def test_status_and_preview_with_no_input_devices(self):
        with tempfile.TemporaryDirectory() as root:
            folder = Path(root)
            token = bytes(range(16))
            remote = RecorderRemote(RecorderStub(folder), queue.Queue(), token, {"127.0.0.1"})
            peer = ("127.0.0.1", 4567)
            result = remote.reply(REQUEST.pack(b"SRQ1", 0, 0, 1, token), peer)
            self.assertIn(b"1|4|720|6|2|", result[REPLY.size:])
            preview = REQUEST.pack(b"SRQ1", 4, 0, 2, token)
            self.assertEqual(REPLY.unpack_from(remote.reply(preview, peer))[2], 1)
            (folder/"mpc-preview.bin").write_bytes(bytes(range(4))*24)
            self.assertEqual(remote.reply(preview, peer)[REPLY.size:], bytes(range(4))*24)


if __name__ == "__main__":
    unittest.main()
