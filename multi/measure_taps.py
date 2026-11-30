"""Run the ARM VST harness on a Key 37 and measure its Art-Net tap sweep."""

import argparse
import io
import json
import socket
import statistics
import subprocess
import tarfile
import threading
import time
from pathlib import Path
from urllib.error import URLError
from urllib.request import urlopen

ROOT = Path(__file__).resolve().parents[1]
ART_DMX = b"Art-Net\0\0\x50\0\x0e"


def bundle(receiver):
    plugin = ROOT / "multi/plugin"
    manifest = json.loads((plugin / "plugin.json").read_text(encoding="utf-8"))
    package = plugin / "build" / f"{manifest['manufacturer']} - VST - {manifest['name']}"
    stream = io.BytesIO()
    with tarfile.open(fileobj=stream, mode="w") as archive:
        archive.add(package / "VST/schema-session-arm32.so", "VST/schema-session-arm32.so")
        archive.add(ROOT / ".build/session-harness", "harness")
        target = f"{receiver} 31001\n".encode()
        entry = tarfile.TarInfo("Content/target.txt")
        entry.size = len(target)
        archive.addfile(entry, io.BytesIO(target))
    return stream.getvalue()


def measure(host, receiver, known_hosts):
    ssh = ["ssh", "-o", "BatchMode=yes", "-o", "StrictHostKeyChecking=yes"]
    if known_hosts:
        ssh += ["-o", f"UserKnownHostsFile={known_hosts}"]
    ssh += [f"root@{host}"]
    run = '''
set -eu
temp=$(mktemp -d /tmp/schema-tap-bench.XXXXXX)
trap 'rm -f "$temp/harness" "$temp/VST/schema-session-arm32.so" "$temp/Content/target.txt"; rmdir "$temp/VST" "$temp/Content" "$temp"' EXIT
tar -xf - -C "$temp"
chmod +x "$temp/harness"
for taps in 0 1 2 4 8; do "$temp/harness" "$temp/VST/schema-session-arm32.so" bench "$taps"; done
"$temp/harness" "$temp/VST/schema-session-arm32.so" bench 8 studio
'''
    frames = []
    marks = {}
    results = []
    stop = threading.Event()
    startup = []

    def read_frames(listener):
        while not stop.is_set():
            try:
                data, peer = listener.recvfrom(1024)
            except TimeoutError:
                continue
            if peer[0] == host and len(data) == 20 and data.startswith(ART_DMX) and data[14:16] == b"\x19\x79":
                frames.append((time.perf_counter(), data[18]))

    def pair(start):
        until = time.monotonic() + 4
        while time.monotonic() < until:
            try:
                with urlopen(f"http://{host}:18792/mpc", timeout=0.3) as response:
                    if b"Apply Studio draft" in response.read():
                        startup.append(1000 * (time.perf_counter() - start))
                        return
            except (URLError, TimeoutError):
                time.sleep(0.04)

    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as listener:
        listener.bind((receiver, 6454))
        listener.settimeout(0.2)
        collector = threading.Thread(target=read_frames, args=(listener,))
        collector.start()
        try:
            with subprocess.Popen([*ssh, run], stdin=subprocess.PIPE, stdout=subprocess.PIPE) as process:
                with process.stdin:
                    process.stdin.write(bundle(receiver))
                for raw in process.stdout:
                    row = raw.decode().split()
                    if row[0] == "bench":
                        key = tuple(map(int, row[1:]))
                        marks[key] = time.perf_counter()
                        if key == (8, 1):
                            threading.Thread(target=pair, args=(marks[key],)).start()
                    elif row[0] == "result":
                        results.append((int(row[1]), int(row[2]), float(row[3]), int(row[4])))
                if process.wait(timeout=10):
                    raise RuntimeError("Key 37 tap benchmark failed")
        finally:
            stop.set()
            collector.join()

    assert len(startup) == 1, "Studio did not answer during the benchmark"
    report = []
    for taps, studio, cpu, rss in results:
        start = marks[taps, studio]
        window = [(when, level) for when, level in frames if start + .25 < when < start + 9.85]
        for step in range(taps + 1):
            steady = [level for when, level in window if start + step + .35 < when < start + step + .85]
            assert len(steady) >= 10 and all(abs(level - step * 25.5) <= 1 for level in steady), (taps, step, steady)
        gaps = [1000 * (b[0] - a[0]) for a, b in zip(window, window[1:])]
        report.append({
            "taps": taps, "studio": bool(studio), "cpu_pct_one_core": cpu, "rss_above_loaded_vst_kib": rss,
            "artnet_frames": len(window), "median_gap_ms": round(statistics.median(gaps), 2),
            "max_gap_ms": round(max(gaps), 2),
        })
    assert len(report) == 6
    return {"studio_first_http_ms": round(startup[0], 1), "runs": report}


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("host")
    parser.add_argument("receiver")
    parser.add_argument("--known-hosts", type=Path)
    parser.add_argument("--output", type=Path, required=True)
    options = parser.parse_args()
    report = measure(options.host, options.receiver, options.known_hosts)
    text = json.dumps(report, indent=2) + "\n"
    with options.output.open("x", encoding="utf-8") as destination:
        destination.write(text)
    print(text, end="")
