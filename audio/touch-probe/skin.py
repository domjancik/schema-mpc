"""Generate the native MPC touch probe around the documented XYPad and Hold button."""

import json
import os
from pathlib import Path
import sys

from PIL import Image, ImageDraw, ImageFont

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from stack_skin import COMPACT, EDGE_TILE_WIDTH, StackSkin, shell_frame, shell_mask, shell_masks


def control(name, kind, data, rect, mapping=(), focus="No"):
    return {
        "version": 2,
        "componentData": {"version": 1, "name": name, "type": kind, "data": data},
        "handle remapping": {"version": 1, "map": [
            {"key": key, "value": f"Parameter {parameter}"} for key, parameter in mapping
        ]},
        "bounds": {"version": 1, "acceptsHWFocus": focus, "showWhenDataModelInvalid": "Show",
                   "whenVisible": "Always", "boundsType": "Absolute", "bounds": rect},
    }


def make_art(folder):
    page = Image.new("RGB", (1280, 628), "#111716")
    draw = ImageDraw.Draw(page)
    draw.rounded_rectangle((24, 136, 763, 482), 12, fill="#19211e", outline="#35463d", width=2)
    draw.rounded_rectangle((786, 28, 1255, 596), 12, fill="#202a25", outline="#35463d", width=2)
    for y in range(148, 473, 16):
        for x in range(40, 755, 16):
            draw.point((x, y), "#526e5d")
    draw.rounded_rectangle((45, 320, 741, 393), 10, fill="#293e4b", outline="#6a9da2", width=2)
    for x in (171, 394, 617):
        draw.rounded_rectangle((x - 12, 313, x + 12, 339), 6, fill="#293e4b", outline="#6a9da2", width=2)
    page.save(folder / "touch-probe-background.png")

    Image.new("RGBA", (24, 24)).save(folder / "touch-probe-puck.png")
    width, height = COMPACT.card_width, COMPACT.height
    pad = EDGE_TILE_WIDTH * 2
    shape = shell_mask(COMPACT, width, socket=1)
    masks = shell_masks(shape, (pad, 0, pad + width * 2, height * 2))
    card = shell_frame(masks, 3).resize((width, height), Image.Resampling.LANCZOS)
    font_file = Path(os.environ["WINDIR"]) / "Fonts" / "segoeui.ttf"
    face = ImageDraw.Draw(card)
    face.text((12, 18), "MODIFY", font=ImageFont.truetype(str(font_file), 11), fill="#c8b4d5")
    face.text((12, 32), "Gain", font=ImageFont.truetype(str(font_file), 20), fill="#e1eae3")
    card.save(folder / "touch-probe-gain.png")

    for state, color in (("off", "#2a3930"), ("on", "#23463a")):
        lamp = Image.new("RGBA", (425, 56))
        ImageDraw.Draw(lamp).rounded_rectangle((0, 0, 424, 55), 8, fill=color, outline="#526e5d")
        lamp.save(folder / f"touch-probe-hold-{state}.png")


def build(package):
    folder = package / "Plugin Skins"
    path = folder / "TUI.json"
    document = json.loads(path.read_text(encoding="utf-8"))
    params = json.loads((package.parent / "params.json").read_text(encoding="utf-8"))["params"]
    handles = {param["name"]: param["index"] for param in params}
    definition = document["pageData"]["componentDefinitions"]["localComponentDefinitions"]
    tab = document["pageData"]["tabs"][0]
    tab["qlinkBoundsData"] = ["0 0 0 0"] * 4
    controls = tab["componentDefinition"]["componentsData"]
    controls.clear()
    bounds = {"version": 2, "acceptsHWFocus": "No", "showWhenDataModelInvalid": "Hide",
              "whenVisible": "Always", "boundsType": "Absolute", "additionalInvalidatingHandles": []}
    editor = StackSkin(controls, definition, bounds)
    make_art(folder)
    controls.append(editor.artwork("Touch probe canvas", "0 0 1280 628", "touch-probe-background.png"))
    edge, x, y = (handles[name] for name in ("Pad Mouse Down", "Touch X", "Touch Y"))
    pad = control("XY pad", "XYPad", {"version": 1, "xPositionHandle": f"ResetOnGestureEnd/Parameter {x}",
                                     "yPositionHandle": f"ResetOnGestureEnd/Parameter {y}",
                                     "image": "touch-probe-puck.png"}, "0 0 720 330")
    clear = {"version": 1, "colour": "00000000", "image": ""}
    definition.append({"key": "schema_touch_pad", "value": {
        "version": 2, "actions": [{"version": 1, "onAction": "Mouse Down", "handler": "Toggle Switch",
                                  "handleName": "Data", "additionalData": ""}],
        "backgroundData": {"version": 1, "focussed": clear, "unfocussed": clear},
        "ignoreMousePresses": False, "disableCoarseDataWheel": True, "componentsData": [pad],
    }})
    controls.append(control("XY probe surface", "schema_touch_pad", {"version": 1, "handleName": "Data"},
                            "34 143 720 330", (("Data", edge),)))
    hold = handles["Hold contact"]
    controls.append(control("Hold candidate", "Button", {
        "version": 2, "onImage": "touch-probe-hold-on.png", "offImage": "touch-probe-hold-off.png",
        "buttonId": 1, "numButtonsInGroup": 1, "handleName": "Data", "gestureBehaviour": "Hold",
    }, "807 327 425 56", (("Data", hold),)))

    readout = handles["XY events"]
    add = editor.add
    add("Probe heading", (14, 25, 739, 58), readout, "Stack touch probe", size=41)
    add("Probe instructions", (14, 89, 740, 38), readout, "Drag Gain onto an input seam, then lift.", size=23)
    add("Pickup branch", (24, 506, 216, 57), handles["Pick up branch"], "Pick up branch", "Toggle Switch", size=26)
    add("Place branch", (250, 506, 215, 57), handles["Place explicitly"], "Place explicitly", "Toggle Switch", size=26)
    add("Cancel branch", (475, 506, 215, 57), handles["Cancel preview"], "Cancel", "Toggle Switch", size=26)
    armed, seam = handles["Branch armed"], handles["Preview seam"]
    add("Add label", (320, 346, 150, 37), seam, "ADD", size=22, centered=True)
    for number, center in enumerate((171, 394, 617), start=1):
        add(f"Seam {number}", (center - 55, 235, 110, 45), seam, f"↓  {number}", size=34, centered=True,
            visible=((armed, 1, 2), (seam, number, 4)))
    cols, rows = 17, 9
    card_cell = handles["Gain card cell"]
    for cell in range(cols * rows):
        row, col = divmod(cell, cols)
        x = max(34, min(754 - COMPACT.card_width, 34 + round(720 * col / (cols - 1)) - COMPACT.card_width // 2))
        y = max(143, min(473 - COMPACT.height, 143 + round(330 * row / (rows - 1)) - COMPACT.height // 2))
        add(f"Gain card {cell}", (x, y, COMPACT.card_width, COMPACT.height), card_cell,
            visible=((card_cell, cell, cols * rows),), image="touch-probe-gain.png")
    add("Move candidate", (792, 47, 440, 46), readout, "Gesture readout", size=33)
    add("Live XY", (792, 109, 440, 52), readout, size=25)
    add("Live edges", (792, 169, 440, 52), handles["Edge events"], size=24)
    add("Placement result", (792, 225, 440, 52), handles["Last placement"], size=25)
    add("Hold label", (808, 327, 422, 56), hold, "Hold here, then lift", size=23, centered=True)
    for row, name in enumerate(("Plain slider", "Reset slider")):
        y = 390 + row * 52
        handle = handles[name]
        add(f"{name} caption", (792, y, 180, 44), handle, name, size=21)
        data_handle = f"Parameter {handle}"
        if row:
            data_handle = f"ResetOnGestureEnd/{data_handle}"
        controls.append(control(name, "Slider", {
            "version": 2, "sliderType": "ColourBar", "direction": "Horizontal",
            "backgroundColour": "ff121b17", "outlineColour": "ff526e5d",
            "valueColour": "ff72dec2", "isBipolar": False, "handleName": data_handle,
        }, f"978 {y + 7} 248 30"))
    add("Clear data", (809, 504, 422, 56), handles["Clear trace"], "Clear counters and preview",
        "Toggle Switch", size=23)
    path.write_text(json.dumps(document, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")

    path = folder / "Q-Links.json"
    qlinks = json.loads(path.read_text(encoding="utf-8"))
    for mapping in [qlinks["Program Mode Q-Links"],
                    *(row["Q-Links"] for row in qlinks["Screen Mode Q-Links"]["map"])]:
        for key in mapping:
            mapping[key] = -1
    path.write_text(json.dumps(qlinks, indent=2) + "\n", encoding="utf-8")


if __name__ == "__main__":
    build(Path(sys.argv[1]))
