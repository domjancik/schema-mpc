"""Run the one-fixture Key 37 OSC spike against a disposable local SchÃƒÂ©ma project."""
import argparse
import json
import math
import pathlib
import select
import socket
import struct
import threading
import time
import urllib.request

TAP = "/mpc/key37/tap/1/level"
GAIN = "/mpc/key37/control/gain"
PROJECT = "Key 37 OSC Tap and Gain"
FIXTURE = "fixture-1"
BEHAVIOR = "Modify.Value.MapTo"
TIMEOUT = 0.250


def osc_float(address, value):
    address = address.encode() + b"\0"
    return address + bytes(-len(address) % 4) + b",f\0\0" + struct.pack(">f", value)


def parse_osc(packet):
    address, _, _ = packet.partition(b"\0")
    padded = (len(address) + 4) & ~3
    if len(packet) != padded + 8 or packet[padded:padded+4] != b",f\0\0":
        return None
    value = struct.unpack(">f", packet[-4:])[0]
    if not math.isfinite(value) or not 0 <= value <= 1:
        return None
    if address == TAP.encode():
        return TAP, value
    if address == GAIN.encode():
        return GAIN, value
    return None


def configure(root):
    registry = root / "registry"
    layout_file = registry / "layouts/init.json"
    layout = json.loads(layout_file.read_text())
    fixture = layout["fixtures"][0]
    fixture.update(name="MPC Tap 1 Dimmer", model="dimmer", address=1, universe=0)
    layout.update(name=PROJECT, fixtures=[fixture])
    layout_file.write_text(json.dumps(layout, indent=2), encoding="utf-8")
    content_file = registry / "content/init.json"
    content = json.loads(content_file.read_text())
    child = {"id": 2, "behavior": "Create.Value.OSC", "properties": {"Name": TAP, "Index": 0, "Default": 0}}
    root = {"id": 1, "behavior": BEHAVIOR, "properties": {"Minimum": 0, "Maximum": 0.5}, "children": [child]}
    content["entries"] = [{"fixture": FIXTURE, "layer": 0, "stack": {"name": "Tap 1 Gain", "root": root}}]
    content_file.write_text(json.dumps(content, indent=2), encoding="utf-8")


def run(args):
    def log(event, **data):
        print(json.dumps({"event": event, "t": round(time.perf_counter(), 6), **data}), flush=True)

    def api(path, payload=None):
        body = None if payload is None else json.dumps(payload).encode()
        req = urllib.request.Request(args.api + path, data=body, headers={"Content-Type": "application/json"})
        with urllib.request.urlopen(req, timeout=0.400) as response:
            data = response.read()
        return json.loads(data)

    pending = None
    applied_gain = 0.5
    gate = threading.Condition()

    def gain_worker():
        nonlocal pending, applied_gain
        applied_request = None
        while True:
            with gate:
                gate.wait_for(lambda: pending is not None and pending != applied_request)
                request = pending
            gain, arrived = request
            try:
                state = api("/api/state/compact")
                project = state["project"]
                if project["name"] != PROJECT:
                    raise ValueError("unexpected desktop project")
                node = project["content"][FIXTURE][0]["root"]
                if node["id"] != 1 or node["behavior"] != BEHAVIOR or node["children"][0]["properties"]["Name"] != TAP:
                    raise ValueError("unexpected gain target")
                revision = state["snapshot"]["revision"]
                if abs(node["properties"]["Maximum"] - gain) >= 0.001:
                    result = api("/api/command", {
                        "expected_revision": revision,
                        "command": {"type": "set_property", "fixture": FIXTURE, "layer": 0,
                                    "node": 1, "key": "Maximum", "value": gain},
                    })
                    applied_gain = gain
                    log("gain_committed", gain=gain, reply=result, ms=round((time.perf_counter()-arrived)*1000, 2))
                else:
                    applied_gain = gain
                applied_request = request
            except (OSError, ValueError, KeyError) as error:
                log("gain_retry", reason=str(error))
                time.sleep(0.150)

    threading.Thread(target=gain_worker, daemon=True).start()
    ingress = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    ingress.bind((args.listen, args.ingress))
    dmx = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    dmx.bind(("127.0.0.1", args.dmx))
    local = ("127.0.0.1", args.osc)
    forward = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    forward.bind(("127.0.0.1", 0))
    last_seen = float("-inf")
    live = False
    level = None
    last_dmx = None
    edge = None
    log("ready", ingress=args.ingress, dmx=args.dmx, peer=args.peer)

    while not args.stop_file.exists():
        ready, _, _ = select.select([ingress, dmx], [], [], 0.025)
        for sock in ready:
            packet, source = sock.recvfrom(2048)
            now = time.perf_counter()
            if sock is ingress:
                if source[0] != args.peer or args.pause_file.exists():
                    continue
                parsed = parse_osc(packet)
                if parsed is None:
                    continue
                address, value = parsed
                if address == GAIN:
                    with gate:
                        if pending is None or abs(pending[0] - value) >= 0.001 or now - pending[1] >= 1:
                            pending = (value, now)
                            gate.notify()
                    continue
                last_seen = now
                if not live:
                    live = True
                    log("tap_connected", level=value)
                if level is None or abs(level - value) > 0.10:
                    expected = round(value * applied_gain * 255)
                    edge = ((now, expected) if last_dmx is not None and abs(expected - last_dmx) > 8 else None)
                    log("tap_edge", level=value, expected=expected)
                level = value
                forward.sendto(packet, local)
            elif packet[:10] == b"Art-Net\0\x00\x50" and len(packet) >= 19:
                channel = packet[18]
                if channel != last_dmx:
                    log("artnet_level", channel=channel)
                    last_dmx = channel
                if edge is not None and now - edge[0] < 0.3 and abs(channel - edge[1]) <= 2:
                    log("tap_to_artnet", channel=channel, ms=round((now - edge[0]) * 1000, 2))
                    edge = None
        if live and time.perf_counter() - last_seen >= TIMEOUT:
            live = False
            level = None
            edge = None
            forward.sendto(osc_float(TAP, 0.0), local)
            log("tap_expired")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--configure", type=pathlib.Path)
    parser.add_argument("--listen", default="0.0.0.0")
    parser.add_argument("--peer", required=True)
    parser.add_argument("--ingress", type=int, default=19101)
    parser.add_argument("--osc", type=int, default=19100)
    parser.add_argument("--dmx", type=int, default=19102)
    parser.add_argument("--api", default="http://127.0.0.1:19104")
    parser.add_argument("--pause-file", type=pathlib.Path, default=pathlib.Path("remote-osc-pause"))
    parser.add_argument("--stop-file", type=pathlib.Path, default=pathlib.Path("remote-osc-stop"))
    args = parser.parse_args()
    if args.configure:
        configure(args.configure)
    else:
        run(args)


if __name__ == "__main__":
    main()
