"""Build the native Schéma card grid from the SDK's generated Stack tab."""

import argparse
import json
from pathlib import Path

from PIL import Image, ImageDraw


PALETTE = [
    ("#253f38", "#77a394"),
    ("#383244", "#a58abb"),
    ("#293e4b", "#6a9da2"),
]
BACKGROUND = "#111716"
CARD_WIDTH = 224
COLUMN_PITCH = 236
ROW_PITCH = 110
CARD_HEIGHT = 122


def bounds(rect, visible=(), focus=False):
    return {
        "version": 1,
        "acceptsHWFocus": "Yes" if focus else "No",
        "showWhenDataModelInvalid": "Show",
        "whenVisible": "Always",
        "boundsType": "Absolute",
        "bounds": " ".join(map(str, rect)),
        "additionalInvalidatingHandles": [
            f"IndexedEnabling/{step}/{count}/Parameter {handle}" for handle, step, count in visible
        ],
    }


def component(name, kind, data, rect, handles=(), visible=(), focus=False):
    return {
        "version": 2,
        "componentData": {"version": 1, "name": name, "type": kind, "data": data},
        "handle remapping": {
            "version": 1,
            "map": [{"key": key, "value": f"Parameter {value}"} for key, value in handles],
        },
        "bounds": bounds(rect, visible, focus),
    }


def label(name, rect, *, text=None, handle="Data", size=24, center=False, colour="ffe1eae3"):
    data = {
        "version": 1,
        "type": "Value" if text is None else "Text",
        "handleName": handle,
        "textStyle": {
            "version": 1,
            "font": {"version": 1, "name": "Titillium Web", "style": "Regular", "height": size},
            "colour": colour,
            "justification": "horizontallyCentred verticallyCentred" if center else "left verticallyCentred",
            "case": "Original",
        },
    }
    if text is not None:
        data["text"] = text
    return component(name, "Label", data, rect)


def image(name, rect, asset, handle=None, frames=None):
    data = {"version": 2, "imageType": "FilmStrip" if handle else "Regular", "image": asset, "colour": "0"}
    if handle:
        data.update({"handleName": handle, "numFrames": frames})
    return component(name, "Image", data, rect)


def card_images(folder, span):
    width = CARD_WIDTH + (span - 1) * COLUMN_PITCH
    body = Image.new("RGBA", (width, CARD_HEIGHT * 6))
    studs = Image.new("RGBA", (width, 14 * 32))
    sockets = Image.new("RGBA", (width, 14 * 6))
    clip = Image.new("RGBA", (width, 36 * 4))
    body_draw = ImageDraw.Draw(body)
    stud_draw = ImageDraw.Draw(studs)
    socket_draw = ImageDraw.Draw(sockets)
    clip_draw = ImageDraw.Draw(clip)
    for index, (fill, border) in enumerate(PALETTE):
        for selected in (False, True):
            top = (index * 2 + selected) * CARD_HEIGHT
            body_draw.rounded_rectangle(
                (1, top + 11, width - 2, top + ROW_PITCH + 9),
                radius=12, fill=fill, outline="#72dec2" if selected else border,
                width=3 if selected else 1,
            )
    for position in range(2 * span - 1):
        mid = CARD_WIDTH // 2 + position * COLUMN_PITCH // 2
        for mask in range(1, 32):
            if mask & (1 << position):
                top = mask * 14
                stud_draw.rounded_rectangle((mid - 20, top + 1, mid + 20, top + 13), radius=4,
                                            fill="#35463d", outline="#a0b2a6", width=1)
        top = (position + 1) * 14
        socket_draw.rounded_rectangle((mid - 21, top + 1, mid + 21, top + 13), radius=4,
                                      fill=BACKGROUND, outline="#a0b2a6", width=1)
    for frame in range(1, 4):
        top = frame * 36
        if frame & 1:
            clip_draw.polygon(((9, top + 18), (20, top + 11), (20, top + 25)), fill="#72dec2")
        if frame & 2:
            clip_draw.polygon(((width - 9, top + 18), (width - 20, top + 11),
                               (width - 20, top + 25)), fill="#72dec2")
    for part, strip in (("body", body), ("studs", studs), ("socket", sockets), ("clip", clip)):
        strip.save(folder / f"audio-card-{span}-{part}.png")


def patch(package):
    folder = package / "Plugin Skins"
    path = folder / "TUI.json"
    tui = json.loads(path.read_text(encoding="utf-8"))
    page = tui["pageData"]
    tab = page["tabs"][0]
    controls = []
    tab["componentDefinition"]["componentsData"] = controls
    tab["qlinkBoundsData"] = ["0 0 0 0"] * 3 + ["786 8 464 600"]
    definitions = page["componentDefinitions"]["localComponentDefinitions"]
    params = json.loads((package.parent / "params.json").read_text(encoding="utf-8"))["params"]
    handles = {param["name"]: param["index"] for param in params}

    def visible(name, step=1, count=2):
        return (handles[name], step, count)

    def group(name, rect, parameter, children, *, clip=(), extra=(), action=None, fill="00000000"):
        key = "audioStack" + str(len(definitions))
        actions = [] if not action else [
            {"version": 1, "onAction": "Mouse Down", "handler": action,
             "handleName": "Data", "additionalData": ""}
        ]
        style = {"version": 1, "colour": fill, "image": ""}
        definitions.append({"key": key, "value": {
            "version": 2, "actions": actions, "ignoreMousePresses": not bool(action),
            "disableCoarseDataWheel": False,
            "backgroundData": {"version": 1, "focussed": style, "unfocussed": style},
            "componentsData": children,
        }})
        mapping = (("Data", handles[parameter]), *extra)
        controls.append(component(name, key, {"version": 1, "handleName": "Data"}, rect, mapping, clip))

    def readout(name, x, y, width, parameter, text=None, *, size=24, clip=()):
        group(name, (x, y, width, 43), parameter,
              [label(name, (0, 0, width, 43), text=text, size=size)], clip=clip)

    def button(title, x, y, width, parameter, clip=()):
        group(title, (x, y, width, 49), parameter,
              [label(title, (0, 0, width, 49), text=title, size=22, center=True)],
              clip=clip, action="Toggle Switch", fill="ff23463a")

    def slider(title, y, parameter, clip=()):
        bar = component("Slider", "Slider", {
            "version": 2, "sliderType": "ColourBar", "direction": "Horizontal",
            "backgroundColour": "ff121b17", "outlineColour": "ff526e5d",
            "valueColour": "ff72dec2", "isBipolar": False, "handleName": "Data",
        }, (0, 5, 419, 29))
        group(title, (800, y, 419, 39), parameter, [bar], clip=clip, action="Q-Link")

    background = Image.new("RGB", (1280, 628), BACKGROUND)
    drawing = ImageDraw.Draw(background)
    drawing.rounded_rectangle((783, 12, 1244, 609), radius=15, fill="#19211e", outline="#35463d")
    for y in range(72, 534, 16):
        for x in range(32, 762, 16):
            drawing.ellipse((x, y, x + 1, y + 1), fill="#35463d")
    background.save(folder / "audio-stack-grid.png")
    controls.append(image("Grid", (0, 0, 1280, 628), "audio-stack-grid.png"))
    for span in range(1, 4):
        card_images(folder, span)
    for cell in range(12):
        row, column = divmod(cell, 3)
        for span in range(1, 4 - column):
            width = CARD_WIDTH + (span - 1) * COLUMN_PITCH
            art = [
                image("Shell", (0, 0, width, CARD_HEIGHT), f"audio-card-{span}-body.png", "Style", 6),
                image("Studs", (0, 0, width, 14), f"audio-card-{span}-studs.png", "Studs", 32),
                image("Socket", (0, ROW_PITCH, width, 14), f"audio-card-{span}-socket.png", "Socket", 6),
                image("Continuation", (0, 34, width, 36), f"audio-card-{span}-clip.png", "Clip", 4),
                label("Block name", (24, 24, width - 48, 64), size=31, center=True),
            ]
            extra = tuple((part.title(), handles[f"{part} {cell}"]) for part in ("style", "studs", "socket", "clip"))
            group(f"Block {cell}.{span}", (40 + column * COLUMN_PITCH, 78 + row * ROW_PITCH, width, CARD_HEIGHT),
                  f"card {cell}", art, clip=(visible(f"span {cell}", span, 4),), extra=extra, action="Toggle Switch")

    readout("Title", 40, 19, 410, "Block", "Schéma Audio", size=34)
    for title, x, width, handle, condition in (
        ("Previous", 40, 125, "Previous block", "Has selection"),
        ("Next", 175, 95, "Next block", "Has selection"),
        ("‹", 340, 60, "Pan left", "More left"),
        ("›", 410, 60, "Pan right", "More right"),
        ("↑ Inputs", 480, 126, "Pan up", "More above"),
        ("↓ Output", 616, 126, "Pan down", "More below"),
    ):
        button(title, x, 551, width, handle, (visible(condition), visible("Catalog mode", 0, 5)))
    inspector = (visible("Catalog mode", 0, 5),)
    property_edit = (*inspector, visible("Has property"))
    readout("Selected", 800, 24, 419, "Selection name", size=38, clip=inspector)
    readout("Property caption", 800, 95, 419, "Field name", "Q2  Property", clip=property_edit)
    readout("Property name", 800, 146, 285, "Field name", size=27, clip=property_edit)
    readout("Property value", 1090, 146, 130, "Field value", size=27, clip=property_edit)
    button("‹", 1080, 91, 65, "Previous property", property_edit)
    button("›", 1153, 91, 65, "Next property", property_edit)
    readout("Value caption", 800, 193, 419, "Value", "Q3  Value", size=20, clip=property_edit)
    slider("Edit value", 235, "Value", property_edit)
    button("Add input", 800, 314, 132, "Add input", (*inspector, visible("Has add"), visible("Has selection")))
    button("Add block", 800, 314, 132, "Add input", (*inspector, visible("Has selection", 0)))
    button("Wrap", 943, 314, 132, "Wrap", (*inspector, visible("Has selection")))
    button("Exchange", 1086, 314, 132, "Exchange", (*inspector, visible("Has selection")))
    button("Move branch", 800, 376, 203, "Mark branch", (*inspector, visible("Can mark")))
    button("Paste branch", 800, 376, 203, "Paste branch", (*inspector, visible("Can paste")))
    button("Delete", 1015, 376, 203, "Delete", (*inspector, visible("Has remove"), visible("Can paste", 0)))
    button("Cancel move", 1015, 376, 203, "Cancel", (*inspector, visible("Can paste")))
    readout("Q-Link map", 800, 501, 419, "Rows", "Q1  Block     Q4  Scroll rows", size=22, clip=inspector)
    readout("Status", 800, 548, 426, "Status", size=21)

    for mode in range(1, 5):
        panel = (visible("Catalog mode", mode, 5),)
        readout("Picker title", 800, 24, 419, "Edit mode", size=36, clip=panel)
        button("Cancel", 800, 486, 202, "Cancel", panel)
        if mode == 4:
            readout("Delete label", 800, 101, 419, "Selection name", size=32, clip=panel)
            readout("Delete detail", 800, 157, 419, "Selection name", "An input is kept in the stack", clip=panel)
            button("Delete block", 1015, 486, 203, "Delete", panel)
            continue
        for category, (title, names) in enumerate((
            ("Create", ["Oscillator", "LFO", "MIDI"]),
            ("Modify", ["Gain", "Envelope", "Filter"]),
            ("Combine", ["Add", "Multiply"]),
        )):
            # The stock knob menu keeps Category a single parameter while the rows stay touch targets.
            options = (*panel, visible("Catalog category", category, 3))
            for index, name in enumerate(names):
                button(name, 800, 163 + 68 * index, 418, name, options)
        # The range selects one of the three category labels above the picker.
        for category, title in enumerate(("Create", "Modify", "Combine")):
            readout("Catalog category", 800 + category * 144, 80, 130, "Category", title, size=22,
                    clip=(*panel, visible("Catalog category", category, 3)))
        slider("Choose category", 123, "Category", panel)

    readouts = {"Selection name", "Field name", "Field value", "Status", "Edit mode"}
    readouts.update(f"card {i}" for i in range(12))
    remove = {f"Parameter {handles[name]}" for name in readouts}
    page["replacementStrings"] = [entry for entry in page["replacementStrings"] if entry["key"] not in remove]
    path.write_text(json.dumps(tui, ensure_ascii=False, indent=2), encoding="utf-8")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("package", type=Path)
    patch(parser.parse_args().package)
