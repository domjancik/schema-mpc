"""Save and load Key 37 test projects using the viewer or the native launcher."""

import argparse
from dataclasses import dataclass
import os
from pathlib import Path
import re
import shlex
import subprocess
import sys
import tempfile
import time
from mpc_native_load import native_load


@dataclass(frozen=True)
class ProjectName:
    stem: str

    def __post_init__(self):
        if not re.fullmatch(r"[a-z0-9][a-z0-9_-]{0,31}", self.stem):
            raise ValueError("Use 1–32 lowercase letters, numbers, hyphens or underscores, without .xpj")

    @property
    def filename(self):
        return self.stem + ".xpj"


class ProjectFlow:
    def __init__(self, ui, exists=None):
        self.ui = ui
        self.exists = exists

    def save_copy(self, project):
        if self.exists is not None and self.exists(project):
            raise FileExistsError(f"{project.filename} already exists in SD Projects")
        ui = self.ui
        ui.click_on("main", 60, 51)
        ui.click_on("menu", 1108, 720)
        ui.click_on("save_options", 637, 207)
        if not ui.visible("save_projects"):
            ui.click_on("save_picker", 1033, 55)
        ui.click_on("save_projects", 892, 678)
        ui.enter_text("save_keyboard", project.stem)
        ui.click_on("save_projects", 1171, 770)
        ui.click_on("menu", 53, 53, timeout=30)
        ui.wait("main")
        if self.exists is not None and not self.exists(project):
            raise RuntimeError(f"The MPC returned to Main but {project.filename} was not found on the SD card")
        ui.verify_text((119, 42, 560, 40), project.stem)

    def load(self, project):
        if self.exists is not None and not self.exists(project):
            raise FileNotFoundError(f"{project.filename} is missing from SD Projects")
        self.open_verified(project)

    def open_verified(self, project):
        ui = self.ui
        if not ui.visible("browser"):
            if ui.visible("startup_sounds") and not ui.visible("main_shortcut"):
                ui.swipe(5, 345, 158)
            if ui.visible("main_shortcut") or ui.visible("startup_sounds"):
                ui.click_on("main_shortcut", 114, 221)
            ui.click_on("main", 60, 51)
            ui.click_on("menu_browser", 115, 571)
        ui.click_on("browser", 88, 147)
        if not ui.visible("browser_projects"):
            ui.click_on("browser", 999, 55)
        ui.wait("browser_projects")
        if not ui.visible("browser_project_filter"):
            ui.click_on("browser_projects", 497, 215)
        ui.wait("browser_project_filter")
        if not ui.visible("browser_search_empty"):
            ui.click_on("browser_projects", 1221, 151)
        ui.click_on("browser_search_empty", 576, 151)
        ui.enter_text("search_keyboard", project.stem)
        ui.click_on("single_project", 535, 333)
        ui.verify_text((483, 310, 700, 45), project.filename)
        ui.click_on("single_project", 1171, 769)
        ui.wait("main", timeout=45)
        ui.verify_text((119, 42, 560, 40), project.stem)


# Coordinates are in the 1280×800 MPC frame, excluding the Viewer toolbar.
LANDMARKS = {
    "main": (118, 22),
    "menu": (1036, 700),
    "menu_browser": (78, 533),
    "save_options": (590, 151),
    "save_picker": (101, 33),
    "save_projects": (281, 34),
    "save_keyboard": (1080, 698),
    "browser": (1120, 756),
    "browser_projects": (77, 34),
    "browser_project_filter": (471, 198),
    "browser_search_empty": (520, 133),
    "search_keyboard": (101, 34),
    "single_project": (502, 256),
    "startup_sounds": (206, 25),
    "main_shortcut": (68, 187),
}


class Viewer:
    TITLE = "Remote Screen - MPC (1280x800)"
    VIEWPORT_TOP = 96

    def __init__(self):
        import ctypes
        import win32api
        import win32con
        import win32gui
        import cv2
        import numpy
        from PIL import Image, ImageGrab, ImageOps

        ctypes.windll.user32.SetProcessDPIAware()
        self.api, self.con, self.gui = win32api, win32con, win32gui
        self.grab, self.cv2, self.array = ImageGrab.grab, cv2, numpy.asarray
        self.image, self.image_ops = Image, ImageOps
        self.handle = self.gui.FindWindow(None, self.TITLE)
        self.templates = {
            name: Image.open(Path(__file__).with_name("project_landmarks") / f"{name}.png").convert("L")
            for name in LANDMARKS
        }
        if any(self.array(landmark).std() < 4 for landmark in self.templates.values()):
            raise RuntimeError("An MPC screen landmark has no visible detail")
        self.origin()

    def origin(self):
        if not self.handle or self.gui.GetForegroundWindow() != self.handle:
            raise RuntimeError("Keep the connected MPC Remote Screen Viewer in the foreground")
        _, _, width, height = self.gui.GetClientRect(self.handle)
        if width != 1280 or height < self.VIEWPORT_TOP + 800:
            raise RuntimeError("Set the MPC viewer to 1:1, windowed, with the full 1280×800 frame visible")
        return self.gui.ClientToScreen(self.handle, (0, self.VIEWPORT_TOP))

    def visible(self, state):
        left, top = LANDMARKS[state]
        expected = self.templates[state]
        actual = self.pixels(left, top, expected.width, expected.height)
        similarity = self.cv2.matchTemplate(actual, self.array(expected), self.cv2.TM_CCOEFF_NORMED)
        return float(similarity[0, 0]) >= 0.90

    def pixels(self, left, top, width, height):
        x, y = self.origin()
        return self.array(self.grab((x + left, y + top, x + left + width,
                                     y + top + height), all_screens=True).convert("L"))

    def verify_text(self, box, expected):
        command = (
            "& ([scriptblock]::Create([IO.File]::ReadAllText($env:MPC_PROJECT_OCR_SCRIPT))) "
            "-Path $env:MPC_PROJECT_OCR_IMAGE"
        )
        ocr_script = Path(__file__).resolve().with_name("Read-MpcText.ps1")
        deadline = time.monotonic() + 8
        actual = ""
        with tempfile.TemporaryDirectory(prefix="schema-mpc-project-") as temp:
            image_path = Path(temp) / "text.png"
            ocr_environment = {**os.environ, "MPC_PROJECT_OCR_SCRIPT": str(ocr_script),
                               "MPC_PROJECT_OCR_IMAGE": str(image_path)}
            while time.monotonic() < deadline:
                pixels = self.pixels(*box)
                image = self.image.fromarray(pixels)
                if pixels[:, -10:].mean() < 128:
                    image = self.image_ops.invert(image)
                image = image.resize((image.width * 2, image.height * 2), self.image.Resampling.BICUBIC)
                self.image_ops.expand(image, border=10, fill=255).save(image_path)
                result = subprocess.run(
                    ["powershell.exe", "-NoProfile", "-NonInteractive", "-Command", command],
                    env=ocr_environment, timeout=8, capture_output=True, text=True,
                )
                if result.returncode:
                    raise RuntimeError(f"Windows OCR failed. {result.stderr.strip()}")
                actual = result.stdout.strip()
                if "".join(actual.casefold().split()) == expected.casefold():
                    return
        raise RuntimeError(f"Expected MPC text {expected!r}, got {actual!r}. Stopped.")

    def wait(self, state, timeout=7):
        deadline = time.monotonic() + timeout
        while True:
            if self.visible(state):
                return
            if time.monotonic() >= deadline:
                raise RuntimeError(f"Expected {state.replace('_', ' ')}. Check the MPC screen; no dialog was dismissed.")
            time.sleep(0.075)

    def click_on(self, state, x, y, timeout=7):
        self.wait(state, timeout)
        self.click(x, y)

    def click(self, x, y):
        left, top = self.origin()
        self.api.SetCursorPos((left + x, top + y))
        self.api.mouse_event(self.con.MOUSEEVENTF_LEFTDOWN, 0, 0, 0, 0)
        try:
            time.sleep(0.035)
        finally:
            self.api.mouse_event(self.con.MOUSEEVENTF_LEFTUP, 0, 0, 0, 0)
        if self.gui.GetForegroundWindow() == self.handle:
            self.api.SetCursorPos((left + 1272, top + 110))

    def swipe(self, x, y, stop_x):
        left, top = self.origin()
        self.api.SetCursorPos((left + x, top + y))
        self.api.mouse_event(self.con.MOUSEEVENTF_LEFTDOWN, 0, 0, 0, 0)
        try:
            for step in range(1, 11):
                time.sleep(0.026)
                left, top = self.origin()
                self.api.SetCursorPos((left + x + (stop_x - x) * step // 10, top + y))
        finally:
            self.api.mouse_event(self.con.MOUSEEVENTF_LEFTUP, 0, 0, 0, 0)

    def enter_text(self, state, value):
        self.click_on(state, 1131, 278)
        deadline = time.monotonic() + 5
        while (self.pixels(112, 254, 950, 48) < 135).mean() > 0.005:
            if time.monotonic() >= deadline:
                raise RuntimeError("The MPC text field did not clear. No filename was submitted.")
            time.sleep(0.075)
        for char in value:
            self.origin()
            code = self.api.VkKeyScan(char)
            if code == -1 or (code >> 8) not in (0, 1):
                raise RuntimeError(f"Cannot send {char!r} with the active Windows keyboard layout")
            key, shift = code & 255, code >> 8
            if shift:
                self.api.keybd_event(self.con.VK_SHIFT, 0, 0, 0)
            try:
                self.api.keybd_event(key, 0, 0, 0)
                time.sleep(0.012)
                self.api.keybd_event(key, 0, self.con.KEYEVENTF_KEYUP, 0)
            finally:
                if shift:
                    self.api.keybd_event(self.con.VK_SHIFT, 0, self.con.KEYEVENTF_KEYUP, 0)
            time.sleep(0.030)
        deadline = time.monotonic() + 5
        while (self.pixels(112, 254, 950, 48) < 135).mean() < 0.005:
            if time.monotonic() >= deadline:
                raise RuntimeError("The MPC did not display the typed filename.")
            time.sleep(0.075)
        self.verify_text((111, 244, 990, 73), value)
        self.click_on(state, 1166, 739)


class SDCard:
    def __init__(self, host, known_hosts):
        self.ssh = ["ssh", "-n", "-T", "-o", "BatchMode=yes", "-o", "StrictHostKeyChecking=yes",
                    "-o", "ConnectTimeout=4", "-o", "ServerAliveInterval=2", "-o", "ServerAliveCountMax=2"]
        if known_hosts:
            self.ssh += ["-o", f"UserKnownHostsFile={known_hosts}"]
        self.ssh += [f"root@{host}"]

    def exists(self, project):
        folder = "/media/MPC-KEYS-37/Projects"
        path = shlex.quote(f"{folder}/{project.filename}")
        command = (
            f"test -d {folder} || exit 3; "
            f"if test -s {path}; then printf present; elif test -e {path}; then exit 4; else printf absent; fi"
        )
        for attempt in range(2):
            try:
                result = subprocess.run([*self.ssh, command], timeout=8, capture_output=True, text=True)
            except subprocess.TimeoutExpired:
                if attempt == 0:
                    continue
                raise
            if result.returncode != 255 or attempt == 1:
                break
        if result.returncode == 3:
            raise RuntimeError("MPC-KEYS-37/Projects is unavailable")
        if result.returncode == 4:
            raise RuntimeError(f"{project.filename} exists but is empty")
        result.check_returncode()
        return result.stdout == "present"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("action", choices=("save-copy", "load", "round-trip"))
    parser.add_argument("name")
    parser.add_argument("--host", default="192.168.1.244")
    parser.add_argument("--known-hosts", type=Path)
    parser.add_argument("--host-key-alias")
    parser.add_argument("--native-restart", action="store_true", help="load a saved project via a one-shot MPC app restart")
    parser.add_argument("--verify-ssh", action="store_true", help="also check the SD file over SSH")
    args = parser.parse_args()
    if args.native_restart and args.action != "load":
        parser.error("--native-restart is available for load only")
    try:
        if args.native_restart:
            if not re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9_-]{0,63}", args.name):
                parser.error("Provide a project basename without .xpj for --native-restart")
            native_load(args.host, f"/media/MPC-KEYS-37/Projects/{args.name}.xpj",
                        args.known_hosts, args.host_key_alias)
            return 0
        args.name = ProjectName(args.name)
        checker = SDCard(args.host, args.known_hosts).exists if args.verify_ssh or args.known_hosts else None
        flow = ProjectFlow(Viewer(), checker)
        started = time.monotonic()
        if args.action in ("save-copy", "round-trip"):
            flow.save_copy(args.name)
            print(f"Saved {args.name.filename} to SD Projects in {time.monotonic() - started:.1f}s", flush=True)
        if args.action in ("load", "round-trip"):
            started = time.monotonic()
            if args.action == "round-trip":
                flow.open_verified(args.name)
            else:
                flow.load(args.name)
            print(f"Loaded {args.name.filename} in {time.monotonic() - started:.1f}s", flush=True)
    except (ValueError, OSError, RuntimeError, subprocess.SubprocessError) as error:
        print(str(error), file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
