"""Record explicitly configured MIDI endpoints on a Key 37 over pinned SSH."""
import argparse
from collections import Counter
import json
from pathlib import Path
import queue
import re
import shlex
import subprocess
import threading
import time

from midi_archive import MidiArchive, valid_message

directions = {"U": "Device to MPC", "D": "MPC to device"}
CIN_LENGTH = (0, 0, 2, 3, 3, 1, 2, 3, 3, 3, 3, 3, 2, 2, 3, 1)
MAX_SYSEX = 65_536


def parse_tap_record(row):
    direction, clock, data = row.decode("ascii").strip().split("\t")
    clock, data = int(clock), bytes.fromhex(data)
    if direction not in directions or clock < 0 or not 0 < len(data) <= MAX_SYSEX:
        raise ValueError("Invalid MIDI tap record")
    return direction, clock, data


class UsbMidi:
    def __init__(self):
        self.sysex = {}

    def feed(self, direction, payload):
        if len(payload) % 4:
            raise ValueError("Truncated USB MIDI event packet")
        for cursor in range(0, len(payload), 4):
            cable, cin = divmod(payload[cursor], 16)
            length = CIN_LENGTH[cin]
            if not length:
                continue
            message = payload[cursor+1:cursor+1+length]
            key = direction, cable
            if cin in (4, 5, 6, 7) and (message[0] == 0xF0 or key in self.sysex):
                if message[0] == 0xF0:
                    self.sysex[key] = bytearray()
                parts = self.sysex[key]
                parts.extend(message)
                if len(parts) > MAX_SYSEX:
                    self.sysex.pop(key)
                elif cin != 4:
                    self.sysex.pop(key)
                    if parts[-1] == 0xF7:
                        yield cable, bytes(parts)
            elif cin not in (4, 6, 7):
                yield cable, message


def readable_ports(inventory):
    client = None
    for line in inventory.splitlines():
        found = re.match(r'^Client\s+(\d+)\s*:\s*"([^"]+)"', line)
        if found:
            client = found.groups()
        found = re.match(r'^\s+Port\s+(\d+)\s*:\s*"([^"]+)"\s*\(([^)]*)\)', line)
        if found and client and found[3].startswith("R"):
            yield f"{client[1]} / {found[2]}", f"{client[0]}:{found[1]}"


def endpoint_address(inventory, name):
    matches = [address for label, address in readable_ports(inventory) if name == label]
    if len(matches) != 1:
        raise ValueError(f"Expected one readable ALSA source named {name}")
    return matches[0]


USB_ENDPOINTS = """
for iface in "$d":*; do
    [ -f "$iface/bInterfaceSubClass" ] || continue
    [ "$(cat "$iface/bInterfaceClass"):$(cat "$iface/bInterfaceSubClass"):$(cat "$iface/bInterfaceProtocol")" = 01:03:00 ] || continue
    for ep in "$iface"/ep_*; do
        [ -f "$ep/type" ] || continue
        [ "$(cat "$ep/type")" = Bulk ] && cat "$ep/bEndpointAddress"
    done
done
"""

USB_INVENTORY = """
set -eu
d=/sys/bus/usb/devices/DEVICE
test "$(cat "$d/idVendor"):$(cat "$d/idProduct")" = EXPECTED
""" + USB_ENDPOINTS + """
cat "$d/busnum" "$d/devnum"
"""

DEVICE_INVENTORY = """
for d in /sys/bus/usb/devices/*; do
    [ -r "$d/idVendor" ] || continue
    endpoints=$(ENDPOINTS)
    [ -n "$endpoints" ] || continue
    label=$(cat "$d/product" 2>/dev/null | tr '\\t\\n' '  ')
    printf 'USB\\t%s\\t%s:%s\\t%s\\t%s\\n' "${d##*/}" "$(cat "$d/idVendor")" "$(cat "$d/idProduct")" "$label" "$(echo "$endpoints" | tr '\\n' ' ')"
done
for card in /sys/class/sound/card[0-9]*; do
    device=$(readlink "$card/device") || continue
    device=${device##*/}
    case "$device" in *:*) printf 'ALSA_CARD\\t%s\\t%s\\n' "${card##*card}" "${device%%:*}";; esac
done
cat /proc/asound/seq/clients
""".replace("ENDPOINTS", USB_ENDPOINTS)


def discovered_devices(inventory):
    devices = []
    covered = set()
    cards = []
    for line in inventory.splitlines():
        fields = line.split("\t")
        if fields[0] == "USB" and len(fields) == 5:
            _, path, identity, label, endpoints = fields
            try:
                resolve_usb(endpoints.split() + ["0", "0"])
            except ValueError:
                continue
            devices.append({"name": f"{label.strip() or identity} (USB {path})", "transport": "usb",
                            "path": path, "id": identity})
            covered.add(path)
        elif fields[0] == "ALSA_CARD" and len(fields) == 3 and fields[1].isdecimal():
            cards.append((int(fields[1]), fields[2]))
    # Legacy kernel raw MIDI reserves four client IDs per card, starting at 16.
    mirrored_clients = {16+4*card for card, path in cards if path in covered and card < 28}
    ports = list(readable_ports(inventory))
    label_counts = Counter(label for label, _ in ports)
    for label, address in ports:
        client = int(address.split(":")[0])
        if client != 0 and client not in mirrored_clients and label_counts[label] == 1:
            devices.append({"name": label, "transport": "alsa", "U": label})
    return devices


def ssh_command(config, config_path):
    known_hosts = config_path.parent / config["known_hosts"]
    return ["ssh", "-F", "none", "-o", "BatchMode=yes", "-o", "StrictHostKeyChecking=yes",
            "-o", f'HostKeyAlias={config["host_key_alias"]}', "-o",
            f'UserKnownHostsFile={known_hosts}', "-o", "ConnectTimeout=4", f'root@{config["host"]}']


def discover(config_path):
    config = json.loads(config_path.read_text(encoding="utf-8-sig"))
    inventory = subprocess.check_output([*ssh_command(config, config_path), DEVICE_INVENTORY],
                                        encoding="utf-8", errors="replace", timeout=6)
    return discovered_devices(inventory)


def resolve_usb(lines):
    if len(lines) < 4 or not all(value.isdecimal() for value in lines[-2:]):
        raise ValueError("USB MIDI device is unplugged or its endpoints are unavailable")
    in_ports = []
    out_ports = []
    for endpoint in lines[:-2]:
        (in_ports if int(endpoint, 16) & 128 else out_ports).append(endpoint)
    if len(in_ports) != 1 or len(out_ports) != 1:
        raise ValueError("Expected one USB MIDI input and output endpoint")
    return [*lines[-2:], in_ports[0], out_ports[0]]


def run_profile(ssh, helper, device, stop, received):
    while not stop.is_set():
        try:
            if device["transport"] == "usb":
                port, identity = device["path"], device["id"]
                if not re.fullmatch(r"[0-9]+-[0-9]+(?:\.[0-9]+)*", port) or not re.fullmatch(
                        r"[0-9a-f]{4}:[0-9a-f]{4}", identity):
                    raise ValueError("USB selection needs a physical sysfs port and VID:PID")
                inventory = subprocess.check_output([*ssh, USB_INVENTORY.replace("DEVICE", port).replace(
                    "EXPECTED", shlex.quote(identity))], text=True, timeout=5).split()
                tap(ssh, [helper, "usb", *resolve_usb(inventory), port], device, stop, received)
            else:
                inventory = subprocess.check_output([*ssh, "cat /proc/asound/seq/clients"], text=True, timeout=5)
                sources = [(direction, endpoint_address(inventory, device[direction]))
                           for direction in directions if direction in device]
                if not sources:
                    raise ValueError("The ALSA device has no mirror source")
                tap(ssh, [helper, "alsa", *(code+address for code, address in sources)],
                    device, stop, received)
        except subprocess.CalledProcessError:
            received(("error", device["name"], "Device unavailable over SSH"))
        except (OSError, ValueError, subprocess.SubprocessError) as error:
            received(("error", device["name"], str(error)[:230]))
        stop.wait(2)


def tap(ssh, command, device, stop, received):
    worker = subprocess.Popen([*ssh, " ".join(map(shlex.quote, command))],
                              stdout=subprocess.PIPE, stdin=subprocess.PIPE)
    rows = queue.Queue(maxsize=256)
    finished = threading.Event()

    def enqueue(row):
        while not stop.is_set() and not finished.is_set():
            try:
                rows.put(row, timeout=.2)
                return
            except queue.Full:
                pass

    def read():
        for row in iter(worker.stdout.readline, b""):
            if stop.is_set() or finished.is_set():
                return
            enqueue((row, time.perf_counter_ns()))
        enqueue(None)

    reader = threading.Thread(target=read, daemon=True)
    reader.start()
    decoder = UsbMidi() if device["transport"] == "usb" else None
    try:
        while not stop.is_set():
            try:
                row = rows.get(timeout=0.2)
            except queue.Empty:
                continue
            if row is None:
                raise OSError("Device tap disconnected or was refused")
            line, capture_ns = row
            if line == b"READY\n":
                received(("ready", device["name"]))
                continue
            direction, source_us, data = parse_tap_record(line)
            if not decoder and direction not in device:
                continue
            events = decoder.feed(direction, data) if decoder else ((None, data),)
            for cable, message in events:
                name = f'{device["name"]} / {directions[direction]}'
                if cable is not None:
                    name += f" / USB cable {cable+1}"
                if valid_message(message):
                    received(("event", name, message, capture_ns, source_us))
    finally:
        finished.set()
        worker.stdin.close()
        try:
            worker.wait(2)
        except subprocess.TimeoutExpired:
            worker.terminate()
            worker.wait(2)
        reader.join(.5)
        worker.stdout.close()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--folder", type=Path, required=True)
    parser.add_argument("--take-start-ns", type=int, required=True)
    parser.add_argument("--config", type=Path, required=True)
    parser.add_argument("--device-index", type=int, action="append")
    parser.add_argument("--device-profile", type=json.loads, action="append")
    args = parser.parse_args()
    capture(args.folder, args.take_start_ns, args.config, args.device_index, args.device_profile)


def capture(folder, take_start_ns, config_path, indices, profiles):
    config = json.loads(config_path.read_text(encoding="utf-8-sig"))
    ssh = ssh_command(config, config_path)
    devices = profiles if profiles is not None else config.get("devices", [])
    if not 0 < len(devices) <= 8 or len({item["name"] for item in devices}) != len(devices):
        raise ValueError("Choose one to eight uniquely labeled devices")
    for device in devices:
        transport = device["transport"]
        if transport == "usb" and all(isinstance(device.get(key), str) for key in ("path", "id")):
            continue
        if transport == "alsa" and any(isinstance(device.get(key), str) for key in directions):
            if all(isinstance(device[key], str) for key in directions if key in device):
                continue
        raise ValueError(f'Invalid MIDI device profile for {device["name"]}')
    if indices is not None:
        if any(not 0 <= index < len(devices) for index in indices):
            raise ValueError("MIDI device selection is out of range")
        devices = [devices[index] for index in sorted(set(indices))]
    helper = config["helper"]
    if not re.fullmatch(r"/media/[A-Za-z0-9._/-]+", helper) or ".." in helper.split("/"):
        raise ValueError("MIDI tap helper must be installed on the MPC media volume")
    archive = MidiArchive(folder, take_start_ns, stem="midi-devices", resume=(folder/"midi-devices.jsonl").exists())
    stop = threading.Event()
    counts, errors, connected = Counter(), {}, set()
    lock = threading.Lock()

    def receive(event):
        with lock:
            if event[0] == "error":
                errors[event[1]] = event[2]
                connected.discard(event[1])
                return
            if event[0] == "ready":
                connected.add(event[1])
                errors.pop(event[1], None)
                return
            _, name, message, stamp, source_us = event
            archive.capture_bytes(name, message, stamp, source_us=source_us)
            counts[name] += 1

    threads = [threading.Thread(target=run_profile, args=(ssh, helper, device, stop, receive),
                                daemon=True) for device in devices]
    for thread in threads:
        thread.start()
    path = folder/"midi-devices-progress.json"

    def report():
        with lock:
            progress = dict(archive.stats(), by_direction=dict(counts), device_errors=dict(errors), devices=[
                {"name": d["name"], "connected": d["name"] in connected, "directions": [directions[key] for key in directions
                  if key in d or d["transport"] == "usb"]} for d in devices])
        part = path.with_suffix(".tmp")
        part.write_text(json.dumps(progress), encoding="utf-8")
        try:
            part.replace(path)
        except PermissionError:
            pass

    while not (folder/"stop-take").exists():
        report()
        time.sleep(.25)
    stop.set()
    for thread in threads:
        thread.join(4)
    archive.close()
    report()


if __name__ == "__main__":
    main()
