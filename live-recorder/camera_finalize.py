"""Verify a closed C922 capture before removing the source of a lossless remux."""

from collections import defaultdict
import hashlib
import json
import os
from pathlib import Path
import subprocess
import tempfile


def packet_signature(path):
    """Hash each stream's encoded packets, timestamps, and codec header."""
    command = [
        "ffmpeg", "-nostdin", "-v", "error", "-xerror", "-copyts", "-i", str(path),
        "-map", "0", "-c", "copy", "-avoid_negative_ts", "disabled",
        "-f", "framehash", "-hash", "sha256", "-",
    ]
    headers = []
    streams = defaultdict(hashlib.sha256)
    with tempfile.TemporaryFile() as log, subprocess.Popen(
        command, stdout=subprocess.PIPE, stderr=log,
    ) as process:
        for line in process.stdout:
            if line.startswith(b"#"):
                headers.append(line)
            elif line.strip():
                index = int(line.split(b",", 1)[0])
                streams[index].update(line)
        if process.wait():
            log.seek(0)
            raise ValueError(f"Cannot verify {path.name}: {log.read().decode(errors='replace').strip()}")
    if not streams:
        raise ValueError(f"No packets found in {path.name}")
    return tuple(headers), {index: digest.digest() for index, digest in streams.items()}


def require_finalized(path):
    result = subprocess.run([
        "ffprobe", "-v", "error", "-show_entries", "format=duration",
        "-of", "default=noprint_wrappers=1:nokey=1", str(path),
    ], capture_output=True, text=True, check=True)
    try:
        duration = float(result.stdout.strip())
    except ValueError:
        duration = 0
    if not 0 < duration < float("inf"):
        raise ValueError(f"{path.name} has no valid finalized duration")


def update_manifest(folder, source, final, temporary):
    manifest = folder / "take.json"
    if not manifest.exists():
        return
    take = json.loads(manifest.read_text(encoding="utf-8-sig"))
    changed = False
    for item in take.get("source_files", []):
        if item["file"] == source.name:
            item["file"] = final.name
            changed = True
    if changed:
        staged = temporary / manifest.name
        staged.write_text(json.dumps(take, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
        os.replace(staged, manifest)


def finalize_camera(folder: Path):
    source = folder / "c922.mkv"
    final = folder / "c922-finalized.mkv"
    if not source.exists():
        require_finalized(final)
        return final

    if source.is_symlink() or final.is_symlink():
        raise ValueError("Camera files must be regular files in the take folder")
    original = source.stat()
    if not source.is_file() or not original.st_size:
        raise ValueError("Camera encoder stopped without a readable file")
    with tempfile.TemporaryDirectory(prefix=".c922-finalizing-", dir=folder) as directory:
        temporary = Path(directory)
        candidate = final
        if not final.exists():
            candidate = temporary / final.name
            subprocess.run([
                "ffmpeg", "-nostdin", "-v", "error", "-xerror", "-copyts",
                "-i", str(source), "-map", "0", "-c", "copy",
                "-avoid_negative_ts", "disabled", str(candidate),
            ], capture_output=True, text=True, check=True)
        require_finalized(candidate)
        if packet_signature(source) != packet_signature(candidate):
            raise ValueError(f"{candidate.name} does not match the original camera stream")
        current = source.stat()
        if (current.st_size, current.st_mtime_ns, current.st_ino) != (
            original.st_size, original.st_mtime_ns, original.st_ino,
        ):
            raise ValueError("Camera capture changed while it was being verified")
        if candidate != final:
            candidate.rename(final)
        update_manifest(folder, source, final, temporary)
        source.unlink()
    return final
