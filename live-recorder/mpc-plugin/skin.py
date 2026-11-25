"""Build the Schéma Recorder native Record and optional Preview skins."""
import json
from pathlib import Path
import sys

from PIL import Image, ImageDraw

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from stack_skin import StackSkin


def save_json(path, data):
    path.write_text(json.dumps(data, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")


def backgrounds(folder):
    for name, panels in (
        ("record", ((24, 88, 768, 510), (790, 88, 1255, 510))),
        ("preview", ((24, 88, 768, 557), (790, 88, 1255, 557))),
    ):
        image = Image.new("RGB", (1280, 628), "#111716")
        draw = ImageDraw.Draw(image)
        for left, top, right, bottom in panels:
            draw.rounded_rectangle((left, top, right, bottom), 12,
                                   fill="#19211e", outline="#35463d", width=2)
        if name == "preview":
            draw.rounded_rectangle((57, 129, 733, 528), 6, fill="#121b17",
                                   outline="#35463d", width=2)
        image.save(folder / f"recorder-{name}.png")

    for key, size in (("action", (216, 56)), ("arm", (222, 53)), ("source", (196, 54)), ("rate", (128, 53))):
        for state, fill, edge in (("off", "#202a25", "#526e5d"), ("on", "#23463a", "#72dec2")):
            image = Image.new("RGBA", size)
            ImageDraw.Draw(image).rounded_rectangle((0, 0, size[0] - 1, size[1] - 1), 9,
                                                    fill=fill, outline=edge, width=2)
            image.save(folder / f"recorder-{key}-{state}.png")
    strip = Image.new("RGB", (56, 48 * 4))
    for level, color in enumerate(("#121b17", "#596863", "#9aada5", "#e1eae3")):
        strip.paste(color, (0, level * 48, 56, (level + 1) * 48))
    strip.save(folder / "recorder-preview-pixel.png")

    meter_width, meter_height, meter_frames = 405, 22, 41
    meter = Image.new("RGB", (meter_width, meter_height * meter_frames), "#121b17")
    draw = ImageDraw.Draw(meter)
    for frame in range(meter_frames):
        y = frame * meter_height
        draw.rectangle((0, y, meter_width - 1, y + meter_height - 1), outline="#526e5d")
        if frame:
            draw.rectangle((2, y + 2, 1 + round((meter_width - 4) * frame / (meter_frames - 1)),
                            y + meter_height - 3), fill="#72dec2")
    meter.save(folder / "recorder-zoom-peak.png")


def component(name, kind, data, rect, handle, visible=None):
    bounds = {"version": 1, "acceptsHWFocus": "No", "showWhenDataModelInvalid": "Hide",
              "whenVisible": "Always", "boundsType": "Absolute", "bounds": " ".join(map(str, rect))}
    if visible is not None:
        bounds.update(version=2, additionalInvalidatingHandles=[f"IndexedEnabling/1/2/Parameter {visible}"])
    return {
        "version": 2,
        "componentData": {"version": 1, "name": name, "type": kind, "data": data},
        "handle remapping": {"version": 1, "map": [{"key": "Data", "value": f"Parameter {handle}"}]},
        "bounds": bounds,
    }


def button(editor, title, art, rect, handle, index=1, count=1, visible=None):
    editor.controls.append(component(title, "Button", {
        "version": 2, "onImage": f"recorder-{art}-on.png", "offImage": f"recorder-{art}-off.png",
        "buttonId": index, "numButtonsInGroup": count, "handleName": "Data", "gestureBehaviour": "Instant",
    }, rect, handle, visible))
    editor.add(title + " caption", rect, handle, title, size=22, centered=True,
               visible=() if visible is None else ((visible, 1, 2),), text_colour="ffe1eae3")


def record_page(editor, handles):
    add = editor.add
    link = handles["Connection"]
    arm = handles["Enable actions"]
    add("Recorder heading", (13, 14, 694, 58), link, "Schéma Recorder", size=40, text_colour="ffe1eae3")
    add("Desktop connection", (818, 15, 430, 55), link, size=27, text_colour="ff72dec2")
    add("Take heading", (38, 102, 710, 47), link, "TAKE", size=21)
    add("Take name", (38, 143, 709, 54), handles["Take"], size=35)
    add("State caption", (38, 204, 195, 30), link, "State", size=21)
    add("Length caption", (259, 204, 195, 30), link, "Elapsed", size=21)
    add("Markers caption", (496, 204, 195, 30), link, "Markers", size=21)
    add("Record state", (38, 233, 211, 46), handles["Take state"], size=30, text_colour="ff72dec2")
    add("Record timer", (259, 233, 225, 46), handles["Elapsed"], size=30)
    add("Marker total", (496, 233, 211, 46), handles["Markers"], size=30)

    add("Desktop message", (38, 282, 685, 36), handles["Recorder message"], size=23)
    add("Enable actions", (55, 337, 222, 53), arm, "Enable actions", "Toggle Switch",
        visible=((arm, 0, 2),), size=22, centered=True, background="ff202a25", text_colour="ffe1eae3")
    add("Disable actions", (55, 337, 222, 53), arm, "Actions enabled", "Toggle Switch",
        visible=((arm, 1, 2),), size=22, centered=True, background="ff23463a", text_colour="ff72dec2")
    add("Record arm hint", (281, 337, 472, 53), link, "Enable, then choose an action", size=22,
        visible=((arm, 0, 2),))
    add("Record arm state", (281, 337, 472, 53), link, "Choose one action", size=22,
        visible=((arm, 1, 2),), text_colour="ff72dec2")
    for index, (title, name) in enumerate((("Start", "Start recording"), ("Stop", "Stop recording"), ("Mark", "Add marker"))):
        rect = (55 + index * 226, 411, 216, 56)
        add(title + " disabled", rect, link, title, size=22, centered=True,
            visible=((arm, 0, 2),), background="ff202a25", text_colour="ff74877a")
        add(title, rect, handles[name], title, "Toggle Switch", visible=((arm, 1, 2),),
            size=22, centered=True, background="ff26332c", text_colour="ffe1eae3")

    add("Sources heading", (804, 101, 410, 45), link, "CAPTURE SOURCES", size=21)
    for row, lane in enumerate(("Camera", "Zoom audio", "MPC screen", "USB MIDI", "USB-DMX", "Art-Net")):
        y = 147 + row * 42
        add(lane + " caption", (804, y, 210, 39), link, lane, size=22)
        add(lane + " status", (1029, y, 211, 39), handles[lane], size=22)
    add("Meter caption", (804, 417, 240, 34), link, "Zoom audio peak", size=21)
    editor.controls.append(component("Audio level readout", "Image", {
        "version": 2, "imageType": "FilmStrip", "colour": "0", "image": "recorder-zoom-peak.png",
        "numFrames": 41, "handleName": "Data",
    }, (822, 454, 405, 22), handles["Zoom peak"]))


def preview_page(editor, handles):
    add = editor.add
    link = handles["Connection"]
    available = handles["Preview available"]
    status = handles["Preview status"]
    add("Preview heading", (13, 14, 709, 58), link, "Take preview", size=40, text_colour="ffe1eae3")
    add("Preview connection", (818, 15, 430, 55), link, size=27, text_colour="ff72dec2")
    add("Preview status", (61, 239, 668, 126), status, size=26, centered=True, visible=((available, 0, 2),))
    for i in range(96):
        row, col = divmod(i, 12)
        editor.controls.append(component(f"Preview cell {i}", "Image", {
            "version": 2, "imageType": "FilmStrip", "colour": "0", "image": "recorder-preview-pixel.png",
            "numFrames": 4, "handleName": "Data",
        }, (60 + col * 56, 136 + row * 48, 56, 48), handles[f"Preview pixel {i}"], available))
    add("Preview source caption", (804, 118, 416, 46), link, "SOURCE", size=21)
    for i, source in enumerate(("MPC screen", "Camera")):
        button(editor, source, "source", (822 + i * 203, 173, 196, 54),
               handles["Preview source"], index=i, count=2)
    add("Preview rate caption", (804, 263, 416, 46), link, "REFRESH RATE", size=21)
    for i, rate in enumerate(("Off", "1 fps", "2 fps")):
        button(editor, rate, "rate", (822 + i * 135, 318, 128, 53),
               handles["Preview rate"], index=i, count=3)
    add("Preview detail", (804, 412, 416, 49), link, "12 × 8 grayscale", size=23)
    add("Preview availability", (804, 459, 416, 49), link, "Available during capture", size=23)


def build(package):
    folder = package / "Plugin Skins"
    backgrounds(folder)
    path = folder / "TUI.json"
    document = json.loads(path.read_text(encoding="utf-8"))
    params = json.loads((package.parent / "params.json").read_text(encoding="utf-8"))["params"]
    handles = {param["name"]: param["index"] for param in params}
    page = document["pageData"]
    definitions = page["componentDefinitions"]["localComponentDefinitions"]
    bounds = {"version": 2, "acceptsHWFocus": "No", "showWhenDataModelInvalid": "Hide",
              "whenVisible": "Always", "boundsType": "Absolute", "additionalInvalidatingHandles": []}
    for tab, name, populate in zip(page["tabs"], ("record", "preview"), (record_page, preview_page)):
        controls = tab["componentDefinition"]["componentsData"]
        controls.clear()
        tab["qlinkBoundsData"] = ["0 0 0 0"] * 4
        editor = StackSkin(controls, definitions, bounds)
        controls.append(editor.artwork(f"{name} canvas", "0 0 1280 628", f"recorder-{name}.png"))
        populate(editor, handles)
    save_json(path, document)

    path = folder / "Q-Links.json"
    qlinks = json.loads(path.read_text(encoding="utf-8"))
    for mapping in [qlinks["Program Mode Q-Links"],
                    *(row["Q-Links"] for row in qlinks["Screen Mode Q-Links"]["map"])]:
        for key in mapping:
            mapping[key] = -1
    save_json(path, qlinks)


if __name__ == "__main__":
    build(Path(sys.argv[1]))
