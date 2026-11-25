"""Bind the shared MPC Stack editor to the Audio graph parameters."""

import argparse
import json
import os
from pathlib import Path
import sys

from PIL import Image, ImageDraw, ImageFont

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from stack_skin import (COMPACT, DETAIL, OVERVIEW, PROPERTY_RULER_HEIGHT, PROPERTY_RULER_WIDTH, STACK_LEFT,
                        StackSkin, card_grid_art, grid_art, macro_tab, stack_controls_art)


def scope_art(folder, columns):
    column_width, height = 5, 48
    width = column_width * columns
    background = Image.new("RGB", (width, height), "#121b17")
    draw = ImageDraw.Draw(background)
    for x in range(0, width, width // 4):
        draw.line((x, 0, x, height - 1), fill="#26332c")
    draw.line((0, height // 2, width - 1, height // 2), fill="#526e5d")
    draw.rectangle((0, 0, width - 1, height - 1), outline="#35463d")
    background.save(folder / "audio-scope-grid.png")

    # Match the scope segment encoding in SignalFeedback.h. The SDK's parameter
    # dump does not include the range of integer parameters.
    levels, banks = 25, 5
    starts_per_bank = levels // banks
    frames = 1 + levels * starts_per_bank
    frame_height, frame_width = 32, 10
    def y(level):
        return 8 + round(108 * (1 - level / (levels - 1)))

    for bank in range(banks):
        strip = Image.new("RGBA", (frame_width, frame_height * frames))
        for start in range(starts_per_bank):
            first_level = bank * starts_per_bank + start
            for end in range(levels):
                frame = 1 + start * levels + end
                # Render the line segment at 4x and keep its ends on the
                # shared y grid so neighboring segments meet without gaps.
                tile = Image.new("RGBA", (4 * frame_width, 4 * frame_height))
                ImageDraw.Draw(tile).line(
                    (0, y(first_level), tile.width - 1, y(end)), fill="#72dec2", width=4)
                strip.paste(tile.resize((frame_width, frame_height), Image.Resampling.LANCZOS),
                            (0, frame * frame_height))
        strip.save(folder / f"audio-scope-segment-{bank}.png")
    return column_width, height, banks, frames


def patch(package):
    folder = package / "Plugin Skins"
    path = folder / "TUI.json"
    data = json.loads(path.read_text(encoding="utf-8"))
    page = data["pageData"]
    tab, macros, diagnostics = page["tabs"]
    definitions = page["componentDefinitions"]["localComponentDefinitions"]
    controls = tab["componentDefinition"]["componentsData"]
    bounds = {"version": 2, "acceptsHWFocus": "No", "showWhenDataModelInvalid": "Hide",
              "whenVisible": "Always", "boundsType": "Absolute", "additionalInvalidatingHandles": []}
    controls.clear()
    tab["qlinkBoundsData"] = ["0 0 0 0"] * 3 + ["786 8 464 620"]
    params = json.loads((package.parent / "params.json").read_text(encoding="utf-8"))["params"]
    handles = {param["name"]: param["index"] for param in params}
    macro_tab(macros, folder, definitions, handles)
    editor = StackSkin(controls, definitions, bounds)
    add = editor.add

    def flag(name, step=1, count=2):
        return handles[name], step, count

    diag_controls = diagnostics["componentDefinition"]["componentsData"]
    diag_controls.clear()
    diagnostics["qlinkBoundsData"] = ["0 0 0 0"] * 4
    diag = StackSkin(diag_controls, definitions, bounds)
    diag_controls.append(diag.artwork("Diagnostics canvas", "0 0 1280 628", "schema-grid.png"))
    level = handles["Local diagnostics"]
    diag.add("Diagnostics title", (38, 18, 650, 66), level, "Local diagnostics", size=39)
    diag.add("Diagnostics description", (38, 100, 960, 52), level,
             "One log line per second with audio, parameter and scope timings.", size=26)
    for state, title in enumerate(("Start timing log", "Stop timing log")):
        diag.add(title, (38, 179, 260, 58), level, title, "Toggle Switch",
                 visible=(flag("Local diagnostics", state),), size=25)

    fonts = Path(os.environ["WINDIR"]) / "Fonts" / "segoeui.ttf"
    grid_art(folder)
    card_grid_art(folder, fonts, DETAIL)
    card_grid_art(folder, fonts, OVERVIEW)
    card_grid_art(folder, fonts, COMPACT)
    stack_controls_art(folder, fonts)
    badge = Image.new("RGBA", (46, 20 * 9))
    draw = ImageDraw.Draw(badge)
    font = ImageFont.truetype(str(fonts), 13)
    for slot in range(1, 9):
        y = 20 * slot
        draw.rounded_rectangle((0, y + 1, 45, y + 18), radius=5, fill="#72dec2")
        draw.text((23, y + 10), f"Out {slot}", anchor="mm", font=font, fill="#111716")
    badge.save(folder / "schema-export-badge.png")
    controls.append(editor.artwork("Stack canvas", "0 0 1280 628", "schema-grid.png"))
    editor.zoom_controls(handles)
    for shown, caption in enumerate(("Live feedback off", "Live feedback on")):
        add(caption, (574, 18, 154, 50), handles["Live feedback"], caption, "Toggle Switch",
            visible=(flag("Live feedback", shown),), size=22.)

    pane = (flag("Catalog mode", 0, 5), flag("Macro mapping editor", 0))
    detail = (flag("Overview", 0, 3),)
    overview = (flag("Overview", 1, 3),)
    compact = (flag("Overview", 2, 3),)
    editor.fold_control(handles, pane)
    seams = []
    for cell in range(DETAIL.columns * DETAIL.rows):
        row, column = divmod(cell, DETAIL.columns)
        hit = handles[f"card {cell}"]
        art = tuple(handles[f"{part} {cell}"] for part in ("style", "studs", "socket"))
        values = [handles[f"Card value {cell * 3 + field}"] for field in range(3)]
        for span in range(1, DETAIL.columns - column + 1):
            conditions = (*detail, flag(f"span {cell}", span, DETAIL.columns + 1))
            editor.card(DETAIL, cell, span, hit, art, conditions, values=values,
                        clipped=handles[f"clip {cell}"], activity=handles[f"Detail activity {cell}"],
                        export_badge=handles[f"Card export {cell}"])
            for position in range(2 * span - 1):
                x = STACK_LEFT + column * DETAIL.column_pitch + DETAIL.connector_x(position) - 32
                y = DETAIL.first_y + row * DETAIL.row_pitch + DETAIL.bottom_y
                seams.append((f"Insert at {cell} {span} {position}", x, y,
                              (*pane, *conditions, flag(f"Selected seam {cell}", position + 1, DETAIL.socket_states))))
    for name, x, y, conditions in seams:
        add(name, (x, y, 64, 50), handles["Wrap"], action="Toggle Switch",
            visible=conditions, image="schema-insert-seam.png")

    editor.overview_cards(OVERVIEW, "Overview", handles, overview, exports=True)
    editor.overview_cards(COMPACT, "Compact", handles, compact, exports=True)

    for grid, view in ((DETAIL, detail), (OVERVIEW, overview), (COMPACT, compact)):
        editor.input_marker(grid, handles["Selected input marker"], (*pane, *view))

    for edge, (name, command, x, y) in enumerate((
        ("More left", "Pan left", 10, 260), ("More right", "Pan right", 730, 260),
        ("More above", "Pan up", 363, 19), ("More below", "Pan down", 363, 542),
    )):
        add(name, (x, y, 44, 48), handles[command], action="Toggle Switch",
            visible=(flag(name),), image=f"schema-edge-{edge}.png")
    add("Earlier", (58, 535, 282, 57), handles["Previous block"], "Previous block", "Toggle Switch")
    add("Later", (436, 535, 284, 57), handles["Next block"], "Next block", "Toggle Switch")
    for enabled, label in enumerate(("Pads", "Pads on")):
        add(label, (345, 535, 86, 57), handles["Pad editing"], label, "Toggle Switch",
            visible=(flag("Pad editing", enabled),), size=21.0, centered=True)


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
    for state in (0, 1):
        direct = (*editable, flag("Mapping state", state, 4))
        add("Value caption", (1140, 229, 100, 50), handles["Value"], "Q3", visible=direct, size=24.)
        add("Numeric value", (814, 276, PROPERTY_RULER_WIDTH, PROPERTY_RULER_HEIGHT), handles["Value"],
            action="Q-Link", visible=(*direct, flag("Enum visible", 0)), slider="wide")
    for state in (1, 2):
        editor.timeline(f"Enum {'mapped' if state == 2 else 'manual'}", 276, handles["Enum count"],
                        handles["Enum label 0"], handles["Value"] if state == 1 else None, handles["Enum cursor"],
                        (*editable, flag("Enum visible"), flag("Mapping state", state, 4)),
                        fine_cursor=True, max_count=8)
    for title, state in (("Assign macro", 1), ("Edit macro", 2)):
        add(title, (796, 325, 184, 40), handles["Open macro mapping"], None, "Toggle Switch",
            label_source=handles["Open macro mapping"],
            visible=(*pane, flag("Mapping state", state, 4)), size=24.0)
    editor.macro_mapping(handles, handles["Field name"], handles["Mapping error"],
                         handles["Property"], handles["Value"])

    editor.slot(handles["Slot position"], handles["Next slot"], (*pane, flag("Has slots")))
    for shown, caption in enumerate(("Show scope", "Hide scope")):
        add(caption, (1070, 550, 151, 26), handles["Show scope"], caption, "Toggle Switch",
            visible=(*pane, flag("Live feedback"), flag("Has selection"), flag("Show scope", shown)), size=21.)
    scope_columns = [p for p in params if p["name"].startswith("Scope column ")]
    bank_params = [p for p in params if p["name"].startswith("Scope bank ")]
    column_width, height, bank_count, frame_count = scope_art(folder, len(scope_columns))
    signal = (*pane, flag("Live feedback"), flag("Show scope"), flag("Has selection"))
    for kind, caption in enumerate(("Signal · 10 ms", "Control · 800 ms"), start=1):
        add(caption, (798, 550, 258, 26), handles["Scope kind 0"], caption,
            visible=(*signal, flag("Scope kind 0", kind, 3)), size=22.)
    add("Scope grid", (818, 576, column_width * len(scope_columns), height), handles["Scope kind 0"],
        visible=signal, image="audio-scope-grid.png")
    for column, (point, band) in enumerate(zip(scope_columns, bank_params, strict=True)):
        rect = f"{818 + column * column_width} 576 {column_width} {height}"
        for bank in range(bank_count):
            segment = editor.artwork(f"Waveform {column}.{bank}", rect,
                                     f"audio-scope-segment-{bank}.png", "Data", frame_count)
            segment["handle remapping"]["map"] = [{"key": "Data", "value": f"Parameter {point['index']}"}]
            segment["bounds"] = {
                **bounds, "bounds": rect, "additionalInvalidatingHandles": [
                    f"IndexedEnabling/{step}/{count}/Parameter {handle}"
                    for handle, step, count in (*signal, (band["index"], bank, bank_count))
                ],
            }
            controls.append(segment)

    editor.commands(pane, (handles["Add input"], (flag("Has add"),)),
                    (handles["Wrap"], (flag("Has selection"),)), (handles["Exchange"], (flag("Has selection"),)),
                    (handles["Mark branch"], (flag("Can mark"),)),
                    (handles["Delete"], (flag("Has remove"), flag("Can paste", 0))),
                    (handles["Paste branch"], (flag("Can paste"),)), (handles["Cancel"], (flag("Can paste"),)))
    add("Undo branch", (998, 324, 242, 40), handles["Undo branch move"], "Undo move", "Toggle Switch",
        visible=(*pane, flag("Can undo branch move")), size=22.)
    add("Status", (277, 18, 294, 50), handles["Status"], visible=pane, size=19.)
    exports = (*pane, flag("Has selection"))
    add("Export label", (23, 593, 139, 34), handles["Audio export"], "Audio export", visible=exports, size=20.0)
    for slot in range(9):
        for state in range(3):
            title = "Off" if slot == 0 else str(slot)
            title += " ✓" if state == 1 else " •" if state == 2 else ""
            add(f"Export slot {slot} state {state}", (152 + slot * 65, 593, 62, 34),
                handles[f"Export choice {slot}"], title, None if state == 2 else "Toggle Switch",
                visible=(*exports, flag(f"Export state {slot}", state, 3)), size=20., centered=True,
                background=("ff21302a", "ff72dec2", "ff161e1b")[state],
                text_colour=("ffb9cabe", "ff111716", "ff84978a")[state])
    add("Export legend", (998, 335, 242, 30), handles["Audio export"], "✓ selected   • occupied",
        visible=(*exports, flag("Can undo branch move", 0)), size=18.)

    editor.categories([handles[f"Show {name}"] for name in ("Create", "Modify", "Combine")],
                      handles["Catalog category"], (flag("Picker active"),))
    for mode in (1, 2, 3):
        picker = (flag("Catalog mode", mode, 5),)
        add(f"Picker title {mode}", (796, 15, 444, 59), handles["Edit mode"], visible=picker, size=42.)
        for category, names in enumerate((("Oscillator", "LFO", "MIDI", "Macro"), ("Gain", "Envelope", "Filter"),
                                          ("Add", "Multiply"))):
            if mode == 2 and category == 0:
                continue
            for row, name in enumerate(names):
                add(f"Catalog {mode} {name}", (796, 202 + row * 61, 444, 55), handles[name], name, "Toggle Switch",
                    visible=(*picker, flag("Catalog category", category, 4)), size=29.)
        add(f"Cancel picker {mode}", (1118, 493, 122, 55), handles["Cancel"], "Cancel", "Toggle Switch",
            visible=picker)

    confirm = (flag("Catalog mode", 4, 5),)
    add("Confirm heading", (796, 18, 444, 65), handles["Delete"], "Delete block?", visible=confirm, size=42.)
    add("Confirm block", (796, 104, 444, 61), handles["Selection name"], visible=confirm, size=36.)
    add("Confirm hint", (796, 172, 444, 50), handles["Delete"], "Its input stays in the stack", visible=confirm)
    add("Confirm delete", (796, 270, 215, 58), handles["Delete"], "Delete", "Toggle Switch", visible=confirm)
    add("Cancel delete", (1021, 270, 219, 58), handles["Cancel"], "Cancel", "Toggle Switch", visible=confirm)

    readouts = {"Selection name", "Field name", "Field value", "Status", "Edit mode"}
    readouts.update(f"card {i}" for i in range(DETAIL.columns * DETAIL.rows))
    readouts.update(f"Overview block {i}" for i in range(OVERVIEW.columns * OVERVIEW.rows))
    readouts.update(f"Compact block {i}" for i in range(COMPACT.columns * COMPACT.rows))
    readouts.update(f"Property label {i}" for i in range(4))
    readouts.update(f"Enum label {i}" for i in range(8))
    readouts.update(f"Card value {i}" for i in range(DETAIL.columns * DETAIL.rows * 3))
    remove = {f"Parameter {handles[name]}" for name in readouts}
    page["replacementStrings"] = [entry for entry in page["replacementStrings"] if entry["key"] not in remove]
    path.write_text(json.dumps(data, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("package", type=Path)
    patch(parser.parse_args().package)
