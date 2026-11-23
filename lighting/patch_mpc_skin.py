"""Put captions on the segment images used by the Key 37 skin."""

from copy import deepcopy
import json
import os
from pathlib import Path
import sys
from math import cos, sin, tau
from PIL import Image, ImageDraw, ImageFilter, ImageFont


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
    tui["pageData"]["replacementStrings"].extend(
        {"key": f"Parameter {index}", "value": ["Empty", "Single", "Wide", "Selected", "Wide selected"]}
        for index in range(46, 52)
    )
    tui["pageData"]["replacementStrings"].append(
        {"key": "Parameter 63", "value": ["Closed", "Add input", "Insert below"]}
    )


def captioned_image(original, name, label, active):
    with Image.open(folder / original) as source:
        image = source.convert("RGBA")
    draw = ImageDraw.Draw(image)
    font = ImageFont.truetype(str(fonts), 19)
    fill = "#082630" if active else "#f6f8fb"
    draw.text((image.width / 2, image.height / 2), label, font=font, fill=fill, anchor="mm")
    image.save(folder / name)


def grid_art():
    background = Image.new("RGB", (1280, 628), "#111716")
    canvas = ImageDraw.Draw(background)
    canvas.rectangle((777, 0, 1279, 627), fill="#202a25")
    canvas.line((777, 0, 777, 627), fill="#35463d", width=2)
    for y in range(11, 628, 20):
        for x in range(11, 777, 20):
            canvas.ellipse((x, y, x + 1, y + 1), fill="#35463d")
    background.save(folder / "schema-grid.png")
    seam = Image.new("RGBA", (128, 100))
    draw = ImageDraw.Draw(seam)
    draw.ellipse((20, 6, 108, 94), fill="#202a25", outline="#72dec2", width=4)
    draw.line((47, 50, 81, 50), fill="#e1eae3", width=4)
    draw.line((64, 33, 64, 67), fill="#e1eae3", width=4)
    seam.resize((64, 50), Image.Resampling.LANCZOS).save(folder / "schema-insert-seam.png")

    frame_width, frame_height = 128, 21
    activity = Image.new("RGBA", (frame_width, frame_height * 38))
    draw = ImageDraw.Draw(activity)
    for step in range(17):
        y = (step + 1) * frame_height
        draw.rounded_rectangle((0, y + 6, 103, y + 14), radius=4, fill="#16231e", outline="#526e5d")
        if step:
            draw.rounded_rectangle((1, y + 7, round(102 * step / 16), y + 13), radius=3, fill="#72dec2")
    for bits in range(8):
        y = (18 + bits) * frame_height
        color = tuple(228 if bits & mask else 24 for mask in (4, 2, 1))
        draw.rounded_rectangle((0, y + 2, 26, y + 18), radius=3, fill=color, outline="#a0b2a6")
    for step in range(12):
        y = (26 + step) * frame_height + 10
        angle = tau * step / 12
        draw.ellipse((2, y - 9, 20, y + 9), outline="#a0b2a6")
        draw.line((11, y, 11 + round(7 * sin(angle)), y - round(7 * cos(angle))), fill="#72dec2", width=2)
    activity.save(folder / "schema-activity.png")

    for width in (306, 624):
        height = 142
        strip = Image.new("RGBA", (width, height * 18))
        for index, (label, fill, edge) in enumerate((
            ("CREATE", "#253f38", "#77a394"),
            ("MODIFY", "#383244", "#a58abb"),
            ("COMBINE", "#293e4b", "#6a9da2"),
        )):
            for studs in range(3):
                shape = Image.new("L", (width * 2, height * 2))
                mask = ImageDraw.Draw(shape)
                mask.rounded_rectangle((4, 24, width * 2 - 5, height * 2 - 4), radius=24, fill=255)
                centers = [width] if studs == 1 else [306, 2 * width - 306] if studs == 2 else []
                for center in centers:
                    mask.rounded_rectangle((center - 24, 4, center + 24, 44), radius=10, fill=255)
                mask.rounded_rectangle((width - 24, (height - 12) * 2, width + 24, height * 2 + 10),
                                       radius=10, fill=0)
                for selected in (0, 1):
                    frame = Image.new("RGBA", shape.size)
                    frame.paste("#72dec2" if selected else edge, (0, 0), shape)
                    frame.paste(fill, (0, 0), shape.filter(ImageFilter.MinFilter(11 if selected else 5)))
                    ImageDraw.Draw(frame).text((44, 56), label, font=ImageFont.truetype(str(fonts), 34),
                                               fill=edge, anchor="lt")
                    frame = frame.resize((width, height), Image.Resampling.LANCZOS)
                    strip.paste(frame, (0, ((index * 3 + studs) * 2 + selected) * height))
        strip.save(folder / f"schema-card-{width}.png")


def stack_tab(tab):
    controls = tab["componentDefinition"]["componentsData"]
    master_bounds = controls[0]["bounds"]
    controls.clear()
    tab["qlinkBoundsData"] = ["0 0 0 0"] * 3 + ["786 8 464 586"]
    grid_art()

    def artwork(name, bounds, filename, handle=None, frames=18):
        definition = {"version": 2, "imageType": "FilmStrip" if handle else "Regular",
                      "colour": "0", "image": filename}
        if handle:
            definition.update({"numFrames": frames, "handleName": handle})
        return {"version": 2, "componentData": {"version": 1, "name": name, "type": "Image",
                                               "data": definition},
                "handle remapping": {"version": 1, "map": []},
                "bounds": {"version": 1, "acceptsHWFocus": "No", "showWhenDataModelInvalid": "Show",
                           "whenVisible": "Always", "boundsType": "Absolute", "bounds": bounds}}

    def add(name, bounds, parameter, fixed=None, action=None, art=None, visible=(), slider=False,
            image=None, size=29.0, activity=None):
        colour = "fff1f3f4" if fixed is None else "ff92a8b1"
        text = {"version": 1, "textStyle": {
            "version": 1,
            "font": {"version": 1, "name": "Titillium Web", "style": "Regular", "height": size},
            "colour": colour, "justification": "left verticallyCentred", "case": "Original",
        }, "type": "Text" if fixed is not None else "Value", "handleName": "Data"}
        if fixed is not None:
            text["text"] = fixed
        label = {
            "version": 2, "componentData": {"version": 1, "name": "label", "type": "Label", "data": text},
            "handle remapping": {"version": 1, "map": []},
            "bounds": {"version": 1, "acceptsHWFocus": "No", "showWhenDataModelInvalid": "Show",
                       "whenVisible": "Always", "boundsType": "Absolute",
                       "bounds": f"18 0 {bounds[2] - 36} {bounds[3]}"},
        }
        key = "schemaStack" + name.replace(" ", "")
        background = "ff26332c" if action and not art and not image else "00000000"
        fill = {"version": 1, "colour": background, "image": image or ""}
        actions = [{"version": 1, "onAction": "Mouse Down", "handler": action,
                    "handleName": "Data", "additionalData": ""}] if action else []
        children = [] if image else [label]
        if art:
            children.insert(0, artwork("shell", f"0 0 {bounds[2]} {bounds[3]}",
                                       f"schema-card-{bounds[2]}.png", "Art"))
        if activity is not None:
            children.append(artwork("Live output", "22 105 128 21", "schema-activity.png", "Activity", 38))
        if slider:
            label["bounds"]["bounds"] = "17 0 122 50"
            drag = deepcopy(label)
            drag["componentData"] = {"version": 1, "name": "edit", "type": "Slider", "data": {
                "version": 2, "sliderType": "ColourBar", "direction": "Horizontal",
                "backgroundColour": "ff121b17", "outlineColour": "ff526e5d",
                "valueColour": "ff72dec2", "isBipolar": False, "handleName": "Data",
            }}
            drag["bounds"]["bounds"] = "143 13 83 23"
            children.append(drag)
        definitions.append({"key": key, "value": {
            "version": 2, "actions": actions,
            "backgroundData": {"version": 1, "focussed": fill, "unfocussed": fill},
            "ignoreMousePresses": not bool(action), "disableCoarseDataWheel": False,
            "componentsData": children,
        }})
        mapping = [{"key": "Data", "value": f"Parameter {parameter}"}]
        if art:
            mapping.append({"key": "Art", "value": f"Parameter {art}"})
        if activity is not None:
            mapping.append({"key": "Activity", "value": f"Parameter {activity}"})
        geometry = {**master_bounds, "acceptsHWFocus": "No", "bounds": " ".join(map(str, bounds))}
        if visible:
            geometry["additionalInvalidatingHandles"] = [
                *master_bounds["additionalInvalidatingHandles"],
                *(f"IndexedEnabling/{step}/{count}/Parameter {handle}" for handle, step, count in visible),
            ]
        controls.append({
            "version": 2, "componentData": {"version": 1, "name": name, "type": key,
                                            "data": {"version": 1, "handleName": "Data"}},
            "handle remapping": {"version": 1, "map": mapping}, "bounds": geometry,
        })

    controls.append(artwork("Stack canvas", "0 0 1280 628", "schema-grid.png"))
    add("Stack heading", (71, 18, 420, 50), 7, "Block stack")
    add("Live feedback", (540, 18, 154, 50), 74, action="Toggle Switch")
    seams = []
    for cell in range(6):
        row, column = divmod(cell, 2)
        for state in (1, 2, 3, 4) if column == 0 else (1, 3):
            width = 306 if state % 2 else 624
            x, y = 71 + column * 318, 77 + row * 130
            add(f"Cell {cell} {state}", (x, y, width, 142), 40 + cell,
                action="Toggle Switch", art=52 + cell, visible=((46 + cell, state, 5),), size=36.0, activity=75 + cell)
            if state >= 3:
                seams.append((cell, state, x + width // 2 - 32, y + 116))
    for cell, state, x, y in seams:
        add(f"Insert at {cell} {state}", (x, y, 64, 50), 65, action="Toggle Switch",
            visible=((46 + cell, state, 5), (63, 0, 4)), image="schema-insert-seam.png")
    add("Earlier", (71, 535, 301, 57), 38, "Up the stack", "Toggle Switch")
    add("Later", (398, 535, 297, 57), 39, "Down the stack", "Toggle Switch")
    pane = ((63, 0, 4),)
    add("Selection heading", (796, 18, 444, 50), 62, "Selected block", visible=pane)
    add("Selection", (796, 70, 444, 60), 62, visible=pane, size=48.0)
    editable = (*pane, (83, 1, 2))
    normal = (*pane, (90, 0, 2))
    moving = (*pane, (90, 1, 2))
    add("Property caption", (796, 146, 167, 50), 81, "Q2   Property", visible=pane)
    add("Property next", (1004, 146, 236, 50), 85, "Next property", "Toggle Switch", visible=editable)
    add("Property name", (796, 205, 206, 50), 81, visible=pane, size=25.0)
    add("Property value", (1004, 205, 236, 50), 82, action="Q-Link", visible=editable, slider=True)
    add("Value caption", (796, 255, 205, 42), 82, "Q3   Edit value", visible=editable, size=24.0)
    add("Bypass", (796, 293, 197, 44), 60, "Bypass", visible=pane)
    add("Bypass value", (1004, 293, 236, 44), 60, action="Toggle Switch", visible=pane)
    add("Slot label", (796, 342, 132, 50), 84, "Q4   Slot", visible=pane)
    add("Slot next", (1100, 342, 140, 50), 86, "Next slot", "Toggle Switch", visible=pane)
    add("Slot value", (910, 342, 183, 50), 84, visible=pane, size=21.0)
    add("Add input", (796, 408, 215, 54), 64, "Add input", "Toggle Switch", visible=pane)
    add("Insert below", (1021, 408, 219, 54), 65, "Insert below", "Toggle Switch", visible=pane)
    add("Mark branch", (796, 474, 215, 54), 87, "Move branch", "Toggle Switch", visible=normal)
    add("Delete block", (1021, 474, 219, 54), 91, "Delete block", "Toggle Switch", visible=normal)
    add("Paste branch", (796, 474, 215, 54), 88, "Paste as input", "Toggle Switch", visible=moving)
    add("Cancel move", (1021, 474, 219, 54), 89, "Cancel move", "Toggle Switch", visible=moving)
    add("Move hint", (796, 537, 444, 42), 89, "Select the new parent", visible=(*moving, (94, 0, 2)))
    add("Edit rejected", (796, 537, 444, 42), 94, "Cannot edit at this block", visible=(*pane, (94, 1, 2)))
    confirm = ((63, 3, 4),)
    add("Confirm heading", (796, 18, 444, 65), 91, "Delete block?", visible=confirm, size=42.0)
    add("Confirm block", (796, 104, 444, 61), 62, visible=confirm, size=36.0)
    add("Confirm hint", (796, 172, 444, 50), 91, "Its inputs stay in the stack", visible=confirm)
    add("Confirm delete", (796, 270, 215, 58), 92, "Delete", "Toggle Switch", visible=confirm)
    add("Cancel delete", (1021, 270, 219, 58), 93, "Cancel", "Toggle Switch", visible=confirm)
    for mode, title in ((1, "Add input"), (2, "Insert below")):
        available = ((63, mode, 4),)
        add(f"Picker title {mode}", (796, 18, 444, 65), 63, title, visible=available, size=42.0)
        for index in range(5):
            add(f"Catalog {mode} {index}", (796, 94 + index * 75, 444, 61), 69 + index,
                action="Toggle Switch", visible=available, size=34.0)
        for index, label in enumerate(("Previous", "Next", "Cancel")):
            param = (67, 68, 66)[index]
            add(f"{label} {mode}", (796 + index * 151, 505, 142, 62), param, label, "Toggle Switch",
                visible=available)


for tab in tui["pageData"]["tabs"]:
    if session_probe and tab["tabName"] == "Stack":
        stack_tab(tab)
        continue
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
if session_probe:
    stack_index = next((index for index, tab in enumerate(tui["pageData"]["tabs"], 1)
                        if tab["tabName"] == "Stack"), None)
    for entry in assignments["Screen Mode Q-Links"]["map"]:
        if entry["Tab"] == stack_index:
            entry["Q-Links"] = {f"Q-Link {index}": -1 for index in range(1, 17)}
            entry["Q-Links"].update({"Q-Link 13": 7, "Q-Link 14": 81, "Q-Link 15": 82, "Q-Link 16": 84})
readout_indices = {index for index, _ in readouts.values()}
for mapping in [
    assignments["Program Mode Q-Links"],
    *(entry["Q-Links"] for entry in assignments["Screen Mode Q-Links"]["map"]),
]:
    for key, parameter in mapping.items():
        if parameter in readout_indices:
            mapping[key] = -1
qlinks.write_text(json.dumps(assignments, indent=4) + "\n", encoding="utf-8")
