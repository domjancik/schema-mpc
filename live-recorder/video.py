"""Supervise a single video source and finalize its Matroska file on Stop."""
import argparse
import ctypes
from ctypes import wintypes
from pathlib import Path
import shutil
import subprocess
import threading
import time


def viewer_handle():
    user = ctypes.windll.user32
    handles = []

    @ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HWND, wintypes.LPARAM)
    def observe(hwnd, _):
        text = ctypes.create_unicode_buffer(256)
        user.GetWindowTextW(hwnd, text, len(text))
        if text.value.startswith("Remote Screen - MPC (1280x800)"):
            handles.append(hwnd)
        return True

    user.EnumWindows(observe, 0)
    if len(handles) != 1:
        raise RuntimeError("Open and connect one MPC Remote Screen Viewer at 1280 × 800")
    return handles[0]



def preview_output(fps):
    return ["-map", "0:v:0", "-vf", f"fps={fps},scale=12:8:flags=area,format=gray",
            "-c:v", "rawvideo", "-threads:v", "1", "-f", "rawvideo", "pipe:1"]


def write_previews(stream, path):
    pending = path.with_suffix(".tmp")
    with stream:
        while len(frame := stream.read(96)) == 96:
            try:
                pending.write_bytes(bytes(level // 64 for level in frame))
                pending.replace(path)
            except OSError:
                # Preview failures should never interrupt the main encoder.
                continue


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", choices=["c922", "mpc"])
    parser.add_argument("folder", type=Path)
    parser.add_argument("--grabber", type=Path, default=Path(__file__).with_name("mpc-capture.exe"))
    parser.add_argument("--filename")
    parser.add_argument("--progress-name")
    parser.add_argument("--preview-fps", type=int, choices=(0, 1, 2, 4), default=0)
    args = parser.parse_args()
    name, folder = args.source, args.folder
    ffmpeg = shutil.which("ffmpeg")
    if ffmpeg is None:
        raise RuntimeError("FFmpeg is missing")
    capture = None
    if name == "c922":
        inputs = ["-f", "dshow", "-framerate", "30", "-video_size", "1920x1080", "-vcodec", "mjpeg",
                  "-i", "video=c922 Pro Stream Webcam"]
        sync_args = []
        filename = "c922.mkv"
    else:
        inputs = ["-f", "rawvideo", "-pixel_format", "bgra", "-video_size", "1280x800",
                  "-framerate", "20", "-use_wallclock_as_timestamps", "1", "-i", "pipe:0"]
        sync_args = ["-fps_mode", "vfr"]
        filename = "mpc-screen-live.mkv"
        with (folder/"mpc-grabber.log").open("ab") as capture_log:
            capture = subprocess.Popen([str(args.grabber), str(viewer_handle())], stdout=subprocess.PIPE,
                                       stderr=capture_log, creationflags=subprocess.CREATE_NO_WINDOW)
    command = [ffmpeg, "-n", "-hide_banner", "-loglevel", "warning", *inputs, *sync_args, "-an",
               "-c:v", "libx264", "-preset", "ultrafast", "-crf", "21" if name == "c922" else "18",
               "-pix_fmt", "yuv420p", "-flush_packets", "1", "-cluster_time_limit", "1000",
               "-progress", str(folder/(args.progress_name or f"{name}-live-progress.txt")), str(folder/(args.filename or filename))]
    if args.preview_fps:
        command.extend(preview_output(args.preview_fps))
    try:
        with (folder/f"{name}-live.stderr.log").open("ab") as errors:
            proc = subprocess.Popen(command, stdin=capture.stdout if capture else subprocess.PIPE, stderr=errors,
                                    stdout=subprocess.PIPE if args.preview_fps else None,
                                    creationflags=subprocess.CREATE_NO_WINDOW)
            if capture:
                capture.stdout.close()
            preview = None
            if proc.stdout:
                preview = threading.Thread(target=write_previews, args=(proc.stdout, folder/f"{name}-preview.bin"),
                                           daemon=True)
                preview.start()
            try:
                while proc.poll() is None and not (folder/"stop-take").exists():
                    time.sleep(0.25)
                if proc.poll() is None:
                    if capture:
                        capture.terminate()   # EOF lets the encoder finalize.
                    else:
                        proc.stdin.write(b"q\n")
                        proc.stdin.flush()
                try:
                    code = proc.wait(8)
                except subprocess.TimeoutExpired:
                    proc.terminate()
                    raise
                if code:
                    raise RuntimeError(f"FFmpeg exited with {code}. See {name}-live.stderr.log.")
            finally:
                if proc.poll() is None:
                    proc.terminate()
                if preview:
                    preview.join(2)
    finally:
        if capture and capture.poll() is None:
            capture.terminate()
            capture.wait(4)


if __name__ == "__main__":
    main()
