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
        def record(role, version=2):
            settings = b"\x04role" + struct.pack("<ff", role, role / 8)
            settings += b"\x05block" + struct.pack("<ff", 0, 0)
            extra = bytes([version])
            if role == 0:
                extra += b'{"output":{"enabled":false}}'
            if version == 3 and role == 0:
                extra = extra[:-2] + b',"target":"192.168.1.106:6454"}}'
            chunk = b"MPCP" + struct.pack("<II", 2, 2) + settings + struct.pack("<I", len(extra)) + extra
            fx = bytearray(160)
            fx[:4], fx[8:12], fx[16:20] = b"CcnK", b"FBCh", b"ScSs"
            struct.pack_into(">I", fx, 156, len(chunk))
            name = "Schéma Session" if version == 3 else "Schema Session"
            return {"description": {"uid": UID, "name": name}, "state": encode_state(fx + chunk)}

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

            with gzip.open(source, "wb") as target:
                target.write(HEADER + json.dumps({"master": record(0, 3), "tap": tap}).encode())
            project, master = read_project(source)
            graph = master.graph()
            graph["content"] = {}
            master.replace(graph)
            current = Path(temp) / "current.xpj"
            write_copy(source, current, project)
            _, state = read_project(current)
            self.assertEqual(state.fx[state.payload_at + 4], 3)
            self.assertEqual(state.graph()["output"]["target"], "192.168.1.106:6454")
