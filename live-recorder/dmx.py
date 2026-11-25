"""Record received ArtDmx datagrams without sending or answering anything."""
import argparse
import base64
from dataclasses import dataclass
from ipaddress import IPv4Address
import json
from pathlib import Path
import socket
import time


RECORD_NAME = "dmx-artnet.jsonl"
PROGRESS_NAME = "dmx-progress.json"


@dataclass(frozen=True)
class ArtDmx:
    universe: int
    sequence: int
    physical_port: int
    channels: bytes


def parse_art_dmx(packet):
    if len(packet) < 18 or packet[:10] != b"Art-Net\0\x00\x50":
        return None
    protocol = int.from_bytes(packet[10:12], "big")
    universe = int.from_bytes(packet[14:16], "little")
    count = int.from_bytes(packet[16:18], "big")
    if protocol < 14 or universe > 32767 or not 2 <= count <= 512 or count % 2 or len(packet) != 18 + count:
        return None
    return ArtDmx(universe, packet[12], packet[13], packet[18:])


def record_frames(folder, datagrams, *, allowed_peer, capture):
    """Write exact levels and receive times. None is an idle polling tick."""
    started = time.time()
    frames = 0
    byte_count = 0
    last_frame = None
    universes = set()
    output = folder / RECORD_NAME
    status = folder / PROGRESS_NAME
    temporary_status = status.with_suffix(".tmp")
    next_progress = time.monotonic() + 0.25

    def publish_progress():
        data = {"frames": frames, "universes": sorted(universes), "bytes": byte_count,
                "started": started, "last_frame": last_frame, "capture": capture}
        temporary_status.write_text(json.dumps(data), encoding="utf-8")
        try:
            temporary_status.replace(status)
        except PermissionError:
            # A Windows reader can hold the old path open momentarily.
            pass

    with output.open("xb") as log:
        publish_progress()
        for datagram in datagrams:
            if datagram is not None:
                packet, peer, timestamp = datagram
                dmx = parse_art_dmx(packet) if allowed_peer is None or peer[0] == allowed_peer else None
                if dmx is not None:
                    row = {"time_ns": timestamp, "peer": f"{peer[0]}:{peer[1]}", "capture": capture,
                           "universe": dmx.universe, "sequence": dmx.sequence,
                           "physical_port": dmx.physical_port,
                           "channels_b64": base64.b64encode(dmx.channels).decode("ascii")}
                    entry = json.dumps(row, separators=(",", ":")).encode("ascii") + b"\n"
                    byte_count += log.write(entry)
                    universes.add(dmx.universe)
                    frames += 1
                    last_frame = timestamp / 1e9
            now = time.monotonic()
            if now >= next_progress:
                log.flush()
                publish_progress()
                next_progress = now + 0.25
        log.flush()
        publish_progress()


def udp_frames(receiver, stop_file):
    check_stop_at = 0.0
    while True:
        now = time.monotonic()
        if now >= check_stop_at:
            if stop_file.exists():
                return
            check_stop_at = now + 0.25
        try:
            packet, peer = receiver.recvfrom(65535)
        except socket.timeout:
            yield None
        else:
            yield packet, peer, time.time_ns()


def listen_address(value):
    host, _, port = value.rpartition(":")
    try:
        address, port = str(IPv4Address(host)), int(port)
        if not 1 <= port <= 65535:
            raise ValueError("port out of range")
    except ValueError as error:
        raise argparse.ArgumentTypeError("Expected an IPv4 address and UDP port, for example 127.0.0.1:19110") from error
    return address, port


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--folder", type=Path, required=True, help="Existing take folder")
    parser.add_argument("--listen", type=listen_address, default="127.0.0.1:19110")
    parser.add_argument("--peer", type=IPv4Address, help="Accept this IPv4 sender only")
    parser.add_argument("--capture", choices=("mirror", "artnet"),
                        help="Provenance in the archive. Inferred from the listener port by default.")
    args = parser.parse_args()
    capture = args.capture or ("artnet" if args.listen[1] == 6454 else "mirror")

    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as receiver:
        # A recorder must fail if another Windows application owns the port.
        if hasattr(socket, "SO_EXCLUSIVEADDRUSE"):
            receiver.setsockopt(socket.SOL_SOCKET, socket.SO_EXCLUSIVEADDRUSE, 1)
        receiver.bind(args.listen)
        receiver.settimeout(0.25)
        print(f"Recording {capture} DMX on UDP {args.listen[0]}:{args.listen[1]}", flush=True)
        record_frames(args.folder, udp_frames(receiver, args.folder / "stop-take"),
                      allowed_peer=str(args.peer) if args.peer is not None else None, capture=capture)


if __name__ == "__main__":
    main()
