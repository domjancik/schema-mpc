import gzip
import json
from pathlib import Path
import struct
import tempfile
import unittest

from xpj_session import HEADER, UID, decode_state, encode_state, read_project, sidecar, write_copy


class XpjTests(unittest.TestCase):
    def test_state_encoding_preserves_padding(self):
        sample = b"\x00\x05\xff\x00"
        self.assertEqual(decode_state(encode_state(sample)), sample)

    def test_project_copy_preserves_other_state_and_assets(self):
        def record(role):
            settings = b"\x04role" + struct.pack("<ff", role, role / 8)
            settings += b"\x05block" + struct.pack("<ff", 0, 0)
            extra = b'\x02{"output":{"enabled":false}}' if role == 0 else b"\x02"
            chunk = b"MPCP" + struct.pack("<II", 2, 2) + settings + struct.pack("<I", len(extra)) + extra
            fx = bytearray(160)
            fx[:4], fx[8:12], fx[16:20] = b"CcnK", b"FBCh", b"ScSs"
            struct.pack_into(">I", fx, 156, len(chunk))
            return {"description": {"uid": UID, "name": "Schema Session"}, "state": encode_state(fx + chunk)}

        with tempfile.TemporaryDirectory() as temp:
            source, output = Path(temp) / "source.xpj", Path(temp) / "output.xpj"
            tap = record(1)
            with gzip.open(source, "wb") as target:
                target.write(HEADER + json.dumps({"master": record(0), "tap": tap}).encode())
            sidecar(source).mkdir()
            (sidecar(source) / "asset.txt").write_text("sample", encoding="utf-8")
            project, master = read_project(source)
            master.replace({"output": {"enabled": True}, "content": {}}, block=2)
            write_copy(source, output, project)
            actual, state = read_project(output)
            self.assertEqual(actual["tap"], tap)
            self.assertEqual(state.graph(), {"output": {"enabled": False}, "content": {}})
            self.assertAlmostEqual(struct.unpack_from("<f", state.fx, state.parameters["block"])[0], 1)
            self.assertEqual((sidecar(output) / "asset.txt").read_text(encoding="utf-8"), "sample")
            self.assertEqual(read_project(source)[1].graph(), {"output": {"enabled": False}})
            with self.assertRaises(FileExistsError):
                write_copy(source, output, project)
