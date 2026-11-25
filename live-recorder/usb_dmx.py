"""Archive full DMX slots from a read-only FTDI usbmon helper on the MPC."""
import argparse
import base64
from pathlib import Path
import json
import queue
import shlex
import struct
import subprocess
import threading
import time

FRAME = struct.Struct("<QB512s")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--folder", type=Path, required=True)
    parser.add_argument("--helper", type=Path, required=True)
    parser.add_argument("--known-hosts", type=Path, required=True)
    parser.add_argument("--host", default="192.168.1.245")
    parser.add_argument("--host-key-alias", default="192.168.1.244")
    parser.add_argument("--usb", default="/sys/bus/usb/devices/2-1.1")
    parser.add_argument("--samples", type=int, default=0, help="Finish after this many frames; zero records until Stop.")
    args = parser.parse_args()
    ssh = ["ssh", "-F", "none", "-o", "BatchMode=yes", "-o", "StrictHostKeyChecking=yes",
           "-o", f"HostKeyAlias={args.host_key_alias}", "-o", f"UserKnownHostsFile={args.known_hosts}",
           "-o", "ConnectTimeout=5", f"root@{args.host}"]
    upload = "set -e; helper=$(mktemp /tmp/schema-usb-dmx.XXXXXX); cat > \"$helper\"; chmod 700 \"$helper\"; printf '%s' \"$helper\""
    helper = subprocess.run([*ssh, upload], input=args.helper.read_bytes(), capture_output=True,
                            check=True, timeout=10).stdout.decode("ascii")
    if not helper.startswith("/tmp/schema-usb-dmx.") or not helper.rsplit(".", 1)[-1].isalnum():
        raise RuntimeError("Unexpected temporary helper filename")
    usb = shlex.quote(args.usb)
    helper = shlex.quote(helper)
    command = f"set -e; trap 'rm -f {helper}' EXIT; {helper} $(cat {usb}/busnum) $(cat {usb}/devnum)"
    worker = subprocess.Popen([*ssh, command], stdout=subprocess.PIPE, stdin=subprocess.PIPE)
    pending = queue.Queue(maxsize=256)

    def receive():
        while raw := worker.stdout.read(FRAME.size):
            if len(raw) != FRAME.size:
                break
            pending.put((time.perf_counter_ns(), time.time_ns(), raw))
        pending.put(None)

    threading.Thread(target=receive, daemon=True).start()
    started = time.time()
    count = 0
    report_at = 0.0
    path = args.folder / "dmx-usb.jsonl"
    try:
        with path.open("x", encoding="utf-8") as log:
            while not (args.folder / "stop-take").exists():
                try:
                    item = pending.get(timeout=0.25)
                except queue.Empty:
                    continue
                if item is None:
                    raise RuntimeError("The USB monitor stream ended")
                pc, wall, raw = item
                kernel_usec, start_code, slots = FRAME.unpack(raw)
                record = {"usbmon_us": kernel_usec, "capture_ns": pc, "wall_ns": wall,
                          "start_code": start_code, "encoding": "base64", "slots": base64.b64encode(slots).decode()}
                log.write(json.dumps(record, separators=(",", ":")) + "\n")
                count += 1
                if time.monotonic() >= report_at or args.samples == count:
                    log.flush()
                    part = args.folder / "usb-dmx-progress.tmp"
                    part.write_text(json.dumps({"frames": count, "slot_count": len(slots), "bytes": log.tell(),
                                                "started": started, "last_frame": wall / 1e9,
                                                "source": "FTDI USB requests"}), encoding="utf-8")
                    try:
                        part.replace(args.folder / "usb-dmx-progress.json")
                    except PermissionError:
                        pass
                    report_at = time.monotonic() + 0.5
                if args.samples == count:
                    break
    finally:
        worker.stdin.close()
        try:
            worker.wait(4)
        except subprocess.TimeoutExpired:
            worker.terminate()
            worker.wait(4)


if __name__ == "__main__":
    main()
