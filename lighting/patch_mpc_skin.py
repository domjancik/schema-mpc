"""Put captions on the segment images used by the Key 37 skin."""

from copy import deepcopy
import json
import os
from pathlib import Path
import sys
from PIL import Image, ImageDraw, ImageFont


folder = Path(sys.argv[1]) / "Plugin Skins"
skin = folder / "TUI.json"
tui = json.loads(skin.read_text(encoding="utf-8"))
fonts = Path(os.environ["WINDIR"]) / "Fonts" / "segoeui.ttf"
definitions = tui["pageData"]["componentDefinitions"]["localComponentDefinitions"]
entries = {entry["key"]: entry for entry in definitions}
editor_probe = "--editor-probe" in sys.argv[2:]
session_probe = "--session" in sys.argv[2:]
choices = {
    "Output": ("Off", "On", "Blackout"),
    "Source": ("Peak", "Block RMS"),
    "Envelope": ("Smooth", "Direct"),
    "Route": ("Art-Net", "USB-DMX"),
    "Graph": ("Built-in", "Imported"),
    "Card stack": ("Idle", "Load"),
}
readout = "USB status"
readout_index = 9
if editor_probe:
    choices = {
        "Model": ("Dimmer", "RGB"),
        "Clamp block": ("Absent", "Present"),
        "Selected block": ("Peak", "Clamp"),
    }
    readout = "Selection"
    readout_index = 7
if editor_probe:
    numeric = deepcopy(entries["knob overlay"])
    numeric["key"] = "schema numeric overlay"
    overlay = numeric["value"]["componentsData"][0]["componentData"]
    overlay["type"] = "NumericOverlay"
    overlay["data"] = {
        "version": 1, "actions": overlay["data"]["actions"], "handleName": "Data",
    }
    definitions.append(numeric)
if session_probe:
    choices = {
        "Output": ("Off", "On", "Blackout"),
        "Route": ("Art-Net", "USB-DMX"),
        "Source": ("Max", "Tap 1", "Tap 2", "Graph"),
        "Studio": ("Off", "On"),
        "Fixture": ("Dimmer A", "Dimmer B"),
        "Insert": ("Idle", "Add", "Wrap"),
        "Reorder": ("Idle", "Up", "Down"),
        "Browse": ("Idle", "Prev", "Next"),
        "Remove": ("Idle", "Delete"),
        "Range": ("1", "10", "100", "1000"),
        "Set property": ("Idle", "Set"),
        "Set DMX": ("Idle", "Set"),
    }
    readout = "Pair PIN"
    readout_index = 5
readouts = {readout: (readout_index, 244)}
if session_probe:
    readouts.update({
        "Studio address": (14, 540),
        "Previous block": (15, 244),
        "Next block": (16, 244),
        "Last edit": (21, 244),
        "Current address": (25, 244),
        "New address": (30, 244),
    })


def captioned_image(original, name, label, active):
    with Image.open(folder / original) as source:
        image = source.convert("RGBA")
    draw = ImageDraw.Draw(image)
    font = ImageFont.truetype(str(fonts), 19)
    fill = "#082630" if active else "#f6f8fb"
    draw.text((image.width / 2, image.height / 2), label, font=font, fill=fill, anchor="mm")
    image.save(folder / name)


for tab in tui["pageData"]["tabs"]:
    controls = tab["componentDefinition"]["componentsData"]
    controls[:] = [component for component in controls
                   if not any(component["componentData"]["name"].startswith(f"{name} seg ")
                              for name in choices)]
    for component in controls:
        control = component["componentData"]
        name = control["name"]
        if editor_probe and name in ("Address", "Universe"):
            definition = deepcopy(entries[control["type"]])
            definition["key"] = f"schema{name}Keypad"
            for action in definition["value"]["actions"]:
                if action["handler"] == "Show Overlay":
                    action["additionalData"] = "schema numeric overlay"
            definitions.append(definition)
            control["type"] = definition["key"]
        if name in readouts:
            _, width = readouts[name]
            definition = deepcopy(entries[control["type"]])
            definition["key"] = "schemaReadout" + name.replace(" ", "")
            labels = [child for child in definition["value"]["componentsData"]
                      if child["componentData"]["type"] == "Label"]
            labels[0]["bounds"]["bounds"] = f"15 12 {width} 36"
            labels[1]["bounds"]["bounds"] = f"15 52 {width} 42"
            definition["value"]["componentsData"] = labels
            definitions.append(definition)
            control["type"] = definition["key"]
            component["bounds"]["acceptsHWFocus"] = "No"
            if name == "Studio address":
                x, y, _, height = component["bounds"]["bounds"].split()
                component["bounds"]["bounds"] = f"{x} {y} {width + 34} {height}"
                left, top, _, group_height = map(int, tab["qlinkBoundsData"][0].split())
                group_width = int(x) + width + 34 + 10 - left
                tab["qlinkBoundsData"][0] = f"{left} {top} {group_width} {group_height}"
        if name not in choices:
            continue
        definition = deepcopy(entries[control["type"]])
        definition["key"] = f"schema{name}"
        definitions.append(definition)
        control["type"] = definition["key"]
        for child in definition["value"]["componentsData"]:
            widget = child["componentData"]
            if widget["type"] != "Button":
                continue
            button = widget["data"]
            index = button["buttonId"]
            for state in ("on", "off"):
                key = state + "Image"
                filename = f"schema_{name.lower().replace(' ', '_')}_{index}_{state}.png"
                captioned_image(button[key], filename, choices[name][index], state == "on")
                button[key] = filename
skin_json = json.dumps(tui, ensure_ascii=False, indent=4)
if editor_probe:
    numeric_key = '"type": "NumericOverlay",'
    start = skin_json.index('"version": 1,', skin_json.index(numeric_key))
    skin_json = skin_json[:start] + '"version": 1, ' + skin_json[start:]
skin.write_text(skin_json + "\n", encoding="utf-8")
qlinks = folder / "Q-Links.json"
assignments = json.loads(qlinks.read_text(encoding="utf-8"))
readout_indices = {index for index, _ in readouts.values()}
for mapping in [
    assignments["Program Mode Q-Links"],
    *(entry["Q-Links"] for entry in assignments["Screen Mode Q-Links"]["map"]),
]:
    for key, parameter in mapping.items():
        if parameter in readout_indices:
            mapping[key] = -1
qlinks.write_text(json.dumps(assignments, indent=4) + "\n", encoding="utf-8")
