"""Read and replace Schéma Session Master state in an offline Key 37 XPJ copy."""

import argparse
from dataclasses import dataclass
import gzip
import json
from pathlib import Path
import shutil
import struct

ALPHABET = ".ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+"
UID = 1399018355
HEADER = b"ACVS\n3.10.1.12\nSerialisableProjectData\njson\nLinux\n"
FX_HEADER_SIZE = 160


def decode_state(text):
    size_text, encoded = text.split(".", 1)
    size = int(size_text)
    if not 0 < size < 1024 * 1024 or len(encoded) != (8 * size + 5) // 6:
        raise ValueError("Unsupported JUCE state size")
    value = sum(ALPHABET.index(char) << (6 * position) for position, char in enumerate(encoded))
    return value.to_bytes(size, "little")


def encode_state(data):
    value = int.from_bytes(data, "little")
    size = len(data)
    return f"{size}." + "".join(ALPHABET[(value >> bit) & 63] for bit in range(0, size * 8, 6))


def plugin_records(value):
    if isinstance(value, dict):
        info = value.get("description")
        if isinstance(info, dict) and info.get("uid") == UID and info.get("name") in ("Schema Session", "Schéma Session"):
            yield value
        for child in value.values():
            yield from plugin_records(child)
    elif isinstance(value, list):
        for child in value:
            yield from plugin_records(child)


@dataclass
class MasterState:
    record: dict
    fx: bytes
    payload_at: int
    parameters: dict[str, int]

    @classmethod
    def read(cls, record):
        fx = decode_state(record["state"])
        if fx[:4] != b"CcnK" or fx[8:12] != b"FBCh" or fx[16:20] != b"ScSs":
            raise ValueError("Unsupported Schéma VST bank wrapper")
        chunk_size, = struct.unpack_from(">I", fx, 156)
        state = fx[FX_HEADER_SIZE:]
        if chunk_size != len(state) or state[:8] != b"MPCP\x02\x00\x00\x00":
            raise ValueError("Unrecognized Schéma VST chunk")
        count, = struct.unpack_from("<I", state, 8)
        offset = 12
        role = None
        parameters = {}
        for _ in range(count):
            length = state[offset]
            name = state[offset + 1:offset + 1 + length]
            offset += 1 + length
            parameters[name.decode()] = FX_HEADER_SIZE + offset
            plain, _normalized = struct.unpack_from("<ff", state, offset)
            if name == b"role":
                role = plain
            offset += 8
        size, = struct.unpack_from("<I", state, offset)
        if offset + 4 + size != len(state) or state[offset + 4:offset + 5] not in (b"\x02", b"\x03") or role is None:
            raise ValueError("Unrecognized Schéma extra state")
        return cls(record, fx, FX_HEADER_SIZE + offset, parameters) if role == 0 else None

    def graph(self):
        return json.loads(self.fx[self.payload_at + 5:])

    def replace(self, graph, block=None):
        graph = {**graph, "output": {**graph["output"], "enabled": False}}
        version = self.fx[self.payload_at + 4:self.payload_at + 5]
        payload = version + json.dumps(graph, separators=(",", ":"), allow_nan=False).encode()
        if len(payload) > 256 * 1024:
            raise ValueError("Schéma graph exceeds the Master state limit")
        fx = bytearray(self.fx[:self.payload_at])
        if block is not None:
            if not 1 <= block <= 64:
                raise ValueError("Block display index must be 1–64")
            struct.pack_into("<ff", fx, self.parameters["block"], block - 1, (block - 1) / 63)
        fx += struct.pack("<I", len(payload)) + payload
        struct.pack_into(">I", fx, 156, len(fx) - FX_HEADER_SIZE)
        if struct.unpack_from(">I", fx, 4)[0]:
            struct.pack_into(">I", fx, 4, len(fx) - 8)
        self.record["state"] = encode_state(fx)


def read_project(source):
    with gzip.open(source, "rb") as stream:
        if stream.read(len(HEADER)) != HEADER:
            raise ValueError("XPJ is outside the tested Key 37 firmware format")
        project = json.load(stream)
    masters = [state for record in plugin_records(project)
               if (state := MasterState.read(record)) is not None]
    if len(masters) != 1:
        raise ValueError(f"Expected exactly one Schéma Session Master, found {len(masters)}")
    return project, masters[0]


def sidecar(path):
    return path.with_name(f"{path.stem}_[ProjectData]")


def write_copy(source, output, project):
    if output.suffix.lower() != ".xpj":
        raise ValueError("Destination must be an .xpj project copy")
    target_assets = sidecar(output)
    source_assets = sidecar(source)
    if output.exists() or target_assets.exists():
        raise FileExistsError("Destination project or sidecar already exists")
    if not source_assets.is_dir():
        raise FileNotFoundError("Copy the source project with its [ProjectData] sidecar")
    shutil.copytree(source_assets, target_assets)
    with output.open("xb") as target:
        with gzip.GzipFile(fileobj=target, mode="wb", mtime=0) as zipped:
            zipped.write(HEADER)
            zipped.write(json.dumps(project, ensure_ascii=False, separators=(",", ":")).encode())


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    actions = parser.add_subparsers(dest="action", required=True)
    actions.add_parser("export-graph")
    replace = actions.add_parser("replace-graph")
    replace.add_argument("graph", type=Path)
    replace.add_argument("output", type=Path)
    replace.add_argument("--select-block", type=int)
    args = parser.parse_args()
    try:
        project, master = read_project(args.source)
        if args.action == "export-graph":
            print(json.dumps(master.graph(), indent=2))
        else:
            master.replace(json.loads(args.graph.read_text(encoding="utf-8")), args.select_block)
            write_copy(args.source, args.output, project)
    except (OSError, ValueError, KeyError, IndexError, OverflowError, struct.error) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
