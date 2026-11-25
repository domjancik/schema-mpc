"""Bind the shared MPC Stack editor to the Audio graph parameters."""

import argparse
import json
import os
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from stack_skin import (DETAIL, PROPERTY_RULER_HEIGHT, PROPERTY_RULER_WIDTH, STACK_LEFT,
                        StackSkin, card_grid_art, grid_art, stack_controls_art)


def patch(package):
    folder = package / "Plugin Skins"
    path = folder / "TUI.json"
    data = json.loads(path.read_text(encoding="utf-8"))
    page = data["pageData"]
    tab = page["tabs"][0]
    definitions = page["componentDefinitions"]["localComponentDefinitions"]
    controls = tab["componentDefinition"]["componentsData"]
    bounds = {"version": 2, "acceptsHWFocus": "No", "showWhenDataModelInvalid": "Hide",
              "whenVisible": "Always", "boundsType": "Absolute", "additionalInvalidatingHandles": []}
    controls.clear()
    tab["qlinkBoundsData"] = ["0 0 0 0"] * 3 + ["786 8 464 600"]
    params = json.loads((package.parent / "params.json").read_text(encoding="utf-8"))["params"]
    handles = {param["name"]: param["index"] for param in params}
    editor = StackSkin(controls, definitions, bounds)
    add = editor.add

    def flag(name, step=1, count=2):
        return handles[name], step, count

    fonts = Path(os.environ["WINDIR"]) / "Fonts" / "segoeui.ttf"
    grid_art(folder)
    card_grid_art(folder, fonts, DETAIL)
    stack_controls_art(folder, fonts)
    controls.append(editor.artwork("Stack canvas", "0 0 1280 628", "schema-grid.png"))
    add("Stack heading", (48, 18, 278, 50), handles["Block"], "Block stack")

    pane = (flag("Catalog mode", 0, 5),)
    seams = []
    for cell in range(DETAIL.columns * DETAIL.rows):
        row, column = divmod(cell, DETAIL.columns)
        hit = handles[f"card {cell}"]
        art = tuple(handles[f"{part} {cell}"] for part in ("style", "studs", "socket"))
        values = [handles[f"Card value {cell * 3 + field}"] for field in range(3)]
        for span in range(1, DETAIL.columns - column + 1):
            conditions = (flag(f"span {cell}", span, DETAIL.columns + 1),)
            editor.card(DETAIL, cell, span, hit, art, conditions, values=values, clipped=handles[f"clip {cell}"])
            for position in range(2 * span - 1):
                x = STACK_LEFT + column * DETAIL.column_pitch + DETAIL.connector_x(position) - 32
                y = DETAIL.first_y + row * DETAIL.row_pitch + DETAIL.bottom_y
                seams.append((f"Insert at {cell} {span} {position}", x, y,
                              (*pane, *conditions, flag(f"Selected seam {cell}", position + 1, DETAIL.socket_states))))
    for name, x, y, conditions in seams:
        add(name, (x, y, 64, 50), handles["Wrap"], action="Toggle Switch",
            visible=conditions, image="schema-insert-seam.png")

    for edge, (name, command, x, y) in enumerate((
        ("More left", "Pan left", 10, 260), ("More right", "Pan right", 730, 260),
        ("More above", "Pan up", 10, 78), ("More below", "Pan down", 363, 542),
    )):
        add(name, (x, y, 44, 48), handles[command], action="Toggle Switch",
            visible=(flag(name),), image=f"schema-edge-{edge}.png")
    add("Earlier", (58, 535, 282, 57), handles["Previous block"], "Previous block", "Toggle Switch")
    add("Later", (436, 535, 284, 57), handles["Next block"], "Next block", "Toggle Switch")

    editable = (*pane, flag("Has property"))
    add("Selection heading", (796, 18, 444, 50), handles["Selection name"], "Selected block", visible=pane)
    add("Selection", (796, 70, 444, 60), handles["Selection name"], visible=pane, size=48.)
    add("Property caption", (796, 134, 160, 46), handles["Field name"], "Q2   Property", visible=editable)
    add("Property next", (1004, 134, 236, 46), handles["Next property"], "Next property", "Toggle Switch",
        visible=editable)
    editor.timeline("Property timeline", 181, handles["Property count"], handles["Property label 0"],
                    handles["Property"], handles["Property cursor"], editable, fine_cursor=True, max_count=4)
    add("Property name", (796, 229, 206, 50), handles["Field name"], visible=editable, size=25.)
    add("Property value", (1004, 229, 136, 50), handles["Field value"], visible=editable, size=26.)
    add("Value caption", (1140, 229, 100, 50), handles["Value"], "Q3", visible=editable, size=24.)
    add("Numeric value", (814, 276, PROPERTY_RULER_WIDTH, PROPERTY_RULER_HEIGHT), handles["Value"],
        action="Q-Link", visible=editable, slider="wide")

    editor.commands(pane, (handles["Add input"], (flag("Has add"),)),
                    (handles["Wrap"], (flag("Has selection"),)), (handles["Exchange"], (flag("Has selection"),)),
                    (handles["Mark branch"], (flag("Can mark"),)),
                    (handles["Delete"], (flag("Has remove"), flag("Can paste", 0))),
                    (handles["Paste branch"], (flag("Can paste"),)), (handles["Cancel"], (flag("Can paste"),)))
    add("Status", (796, 557, 444, 42), handles["Status"], size=23.)

    editor.categories([handles[f"Show {name}"] for name in ("Create", "Modify", "Combine")],
                      handles["Catalog category"], (flag("Picker active"),))
    for mode in (1, 2, 3):
        picker = (flag("Catalog mode", mode, 5),)
        add(f"Picker title {mode}", (796, 15, 444, 59), handles["Edit mode"], visible=picker, size=42.)
        for category, names in enumerate((("Oscillator", "LFO", "MIDI"), ("Gain", "Envelope", "Filter"),
                                          ("Add", "Multiply"))):
            if mode == 2 and category == 0:
                continue
            for row, name in enumerate(names):
                add(f"Catalog {mode} {name}", (796, 202 + row * 61, 444, 55), handles[name], name, "Toggle Switch",
                    visible=(*picker, flag("Catalog category", category, 4)), size=29.)
        add(f"Cancel picker {mode}", (1118, 518, 122, 55), handles["Cancel"], "Cancel", "Toggle Switch",
            visible=picker)

    confirm = (flag("Catalog mode", 4, 5),)
    add("Confirm heading", (796, 18, 444, 65), handles["Delete"], "Delete block?", visible=confirm, size=42.)
    add("Confirm block", (796, 104, 444, 61), handles["Selection name"], visible=confirm, size=36.)
    add("Confirm hint", (796, 172, 444, 50), handles["Delete"], "Its input stays in the stack", visible=confirm)
    add("Confirm delete", (796, 270, 215, 58), handles["Delete"], "Delete", "Toggle Switch", visible=confirm)
    add("Cancel delete", (1021, 270, 219, 58), handles["Cancel"], "Cancel", "Toggle Switch", visible=confirm)

    readouts = {"Selection name", "Field name", "Field value", "Status", "Edit mode"}
    readouts.update(f"card {i}" for i in range(DETAIL.columns * DETAIL.rows))
    readouts.update(f"Property label {i}" for i in range(4))
    readouts.update(f"Card value {i}" for i in range(DETAIL.columns * DETAIL.rows * 3))
    remove = {f"Parameter {handles[name]}" for name in readouts}
    page["replacementStrings"] = [entry for entry in page["replacementStrings"] if entry["key"] not in remove]
    path.write_text(json.dumps(data, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("package", type=Path)
    patch(parser.parse_args().package)
