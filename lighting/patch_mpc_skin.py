"""Put captions on the segment images used by the Key 37 skin."""

from copy import deepcopy
import json
import os
from pathlib import Path
import sys
from PIL import Image, ImageDraw, ImageFont

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from stack_skin import (macro_tab, stack_qlinks, CATEGORIES, COMPACT, DETAIL, OVERVIEW, PROPERTY_RULER_HEIGHT, PROPERTY_RULER_WIDTH,
                        STACK_LEFT, StackSkin, card_grid_art, grid_art, stack_controls_art)
from scene_skin import fixture_pages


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
        "Insert": ("Idle", "Add", "Wrap"),
        "Reorder": ("Idle", "Up", "Down"),
        "Browse": ("Idle", "Prev", "Next"),
        "Remove": ("Idle", "Delete"),
        "Range": ("1", "10", "100", "1000"),
        "Set property": ("Idle", "Set"),
        "Set patch": ("Idle", "Set"),
        "Apply IP": ("Idle", "Apply"),
        "Use SD IP": ("Idle", "Reset"),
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
        "Current patch": (25, 244),
        "Art-Net IP": (318, 244),
        "Patch status": (320, 244),
        "USB-DMX status": (537, 244),
        "New address": (30, 244),
    })
    # A generated 0/1 replacement takes precedence over the VST display text.
    readout_handles = {f"Parameter {index}" for index, _ in readouts.values()}
    replacements = tui["pageData"]["replacementStrings"]
    replacements[:] = [entry for entry in replacements if entry["key"] not in readout_handles]
    replacements.append(
        {"key": "Parameter 63", "value": ["Closed", "Add input", "Insert below", "Delete block", "Exchange block"]},
    )


def captioned_image(original, name, label, active):
    with Image.open(folder / original) as source:
        image = source.convert("RGBA")
    draw = ImageDraw.Draw(image)
    font = ImageFont.truetype(str(fonts), 19)
    if font.getlength(label) > image.width - 6:
        font_size = int(19 * (image.width - 6) / font.getlength(label))
        font = ImageFont.truetype(str(fonts), font_size)
    fill = "#082630" if active else "#f6f8fb"
    draw.text((image.width / 2, image.height / 2), label, font=font, fill=fill, anchor="mm")
    image.save(folder / name)


def color_controls_art(presets):
    strip = Image.new("RGBA", (64, 512 * 8))
    draw = ImageDraw.Draw(strip)
    for frame in range(512):
        color = tuple(round(255 * ((frame >> shift) & 7) / 7) for shift in (6, 3, 0))
        draw.rectangle((0, frame * 8, 63, frame * 8 + 7), fill=color)
    strip.save(folder / "schema-color-swatch.png")
    for hex_color in presets:
        image = Image.new("RGBA", (50, 44))
        ImageDraw.Draw(image).rounded_rectangle((1, 1, 48, 42), radius=7, outline="#788f83", width=2, fill=hex_color)
        image.save(folder / f"schema-color-{hex_color[1:]}.png")


POCKET_COLORS = (
    ("#17201b", "#334339"), ("#244b3a", "#72dec2"), ("#3c3454", "#c4a6f3"),
    ("#213e57", "#80c7fa"), ("#4e3d20", "#efbd64"), ("#4a2e4b", "#e8a6e6"),
    ("#522c35", "#f794a7"), ("#303731", "#a0b2a6"), ("#2d6054", "#dcfff4"),
    ("#27332d", "#63786b"),
)


def pocket_pad_art(filename, width, height):
    strip = Image.new("RGBA", (width, height * len(POCKET_COLORS)))
    draw = ImageDraw.Draw(strip)
    for frame, (fill, border) in enumerate(POCKET_COLORS):
        top = frame * height
        draw.rounded_rectangle((0, top, width - 1, top + height - 1),
                               radius=5, fill=fill, outline=border, width=1)
    strip.save(folder / filename)


def pocket_grid(editor, handles, bounds, page="Stack", full=False, *, visible=(), center_labels=False):
    origin_x, origin_y, width, height, gap = bounds
    asset = f"schema-pocket-{page.lower()}.png"
    pocket_pad_art(asset, width, height)
    if not full:
        symbols = "+×←→↑↓↩⇧●■›‹⚑"
        frames = len(symbols) + 1
        icon_asset = f"schema-pocket-symbols-{width}x{height}.png"
        strip = Image.new("RGBA", (width, height * frames))
        icon_font = ImageFont.truetype(str(fonts.with_name("seguisym.ttf")), min(width, height) - 5)
        for frame, glyph in enumerate(symbols, 1):
            icon = Image.new("RGBA", (width, height))
            draw = ImageDraw.Draw(icon)
            left, top, right, bottom = draw.textbbox((0, 0), glyph, font=icon_font)
            draw.text(((width - left - right) // 2, (height - top - bottom) // 2),
                      glyph, fill="#e1eae3", font=icon_font)
            strip.paste(icon, (0, frame * height))
        strip.save(folder / icon_asset)
    visible = (*visible, (handles["Pocket connected"], 1, 2))
    for pad in range(16):
        x = origin_x + (pad % 4) * (width + gap)
        y = origin_y + (pad // 4) * (height + gap)
        suffix = pad + 1
        prefix = f"Pocket {page} {'full' if full else 'mini'}"
        editor.add(f"{prefix} background {suffix}", (x, y, width, height),
                   handles[f"Pocket color {suffix}"], "",
                   strip=(asset, handles[f"Pocket color {suffix}"], len(POCKET_COLORS)),
                   visible=visible, centered=True)
        label = "full" if full else "short"
        bottom_label = full and not center_labels
        label_height = 19 if bottom_label else height
        editor.add(f"{prefix} action {suffix}", (x, y + (height - 22 if bottom_label else 0), width, label_height),
                   handles[f"Pocket {label} label {suffix}"], visible=visible, centered=True,
                   size=19 if center_labels else 17 if full else 15 if width >= 24 else 13.5,
                   text_colour="ffe1eae3")
        label_control = definitions[-1]["value"]["componentsData"][0]
        inset = 3 if full else 0
        label_control["bounds"]["bounds"] = f"{inset} 0 {width - 2 * inset} {label_height}"
        if not full:
            handle = handles[f"Pocket short label {suffix}"]
            editor.add(f"{prefix} symbol {suffix}", (x, y, width, height), handle,
                       strip=(icon_asset, handle, frames), visible=visible)


def pocket_cursor(editor, handles):
    for level, grid in enumerate((DETAIL, OVERVIEW, COMPACT)):
        width, height = grid.card_width, grid.height
        asset = f"schema-pocket-cursor-{level}.png"
        image = Image.new("RGBA", (width, height))
        draw = ImageDraw.Draw(image)
        for x, dx in ((7, 1), (width - 8, -1)):
            for y, dy in ((grid.body_top + 7, 1), (height - 2 - 7, -1)):
                draw.line([(x, y + 10 * dy), (x, y), (x + 10 * dx, y)], fill="#e4c9ff", width=3)
        image.save(folder / asset)
        for row in range(grid.rows):
            for column in range(grid.columns):
                cell = 1 + row * grid.columns + column
                editor.add(f"Pocket cursor {level} {cell}",
                           (STACK_LEFT + column * grid.column_pitch,
                            grid.first_y + row * grid.row_pitch, width, height),
                           handles["Pocket cursor cell"], "", image=asset,
                           visible=((handles["Overview"], level, 3),
                                    (handles["Pocket cursor cell"], cell, 43)))


def pocket_input_seams(editor, handles):
    width, height = 777, 24
    frames = 2 * COMPACT.columns + 3
    row_handle, position_handle = handles["Pocket seam row"], handles["Pocket seam position"]
    images = {}
    for direction in ("gap", "left", "right"):
        with Image.open(folder / f"schema-input-{direction}.png") as image:
            images[direction] = image.convert("RGBA")
    for level, grid in enumerate((DETAIL, OVERVIEW, COMPACT)):
        edge = 2 * grid.columns
        asset = f"schema-pocket-seam-{level}.png"
        strip = Image.new("RGBA", (width, frames * height))
        for position in range(edge + 3):
            if position == edge + 1:
                x, direction = STACK_LEFT + 9, "left"
            elif position == edge + 2:
                x, direction = STACK_LEFT + grid.columns * grid.column_pitch - 16, "right"
            else:
                x = STACK_LEFT + (position * grid.column_pitch - (grid.column_pitch - grid.card_width)) // 2
                direction = "gap"
            strip.paste(images[direction], (x - 18, position * height))
        strip.save(folder / asset)
        for row in range(grid.rows):
            y = grid.first_y + row * grid.row_pitch + grid.body_top - height
            editor.add(f"Pocket seam row {level} {row + 1}", (0, y, width, height), row_handle,
                       strip=(asset, position_handle, frames),
                       visible=((handles["Overview"], level, 3), (row_handle, row + 1, COMPACT.rows + 1)))


def pocket_page(session, handles, bounds):
    tab = deepcopy(session)
    tab["tabName"] = "Pocket"
    tab["fnKeySubIndex"] = 1
    tab["qlinkBoundsData"] = ["0 0 0 0"] * 4
    controls = tab["componentDefinition"]["componentsData"]
    controls.clear()
    editor = StackSkin(controls, definitions, bounds)
    add = editor.add
    connected = handles["Pocket connected"]
    online = ((connected, 1, 2),)
    offline = ((connected, 0, 2),)
    selection = handles["Pocket guide selection"]
    topic = handles["Pocket guide topic"]
    add("Pocket page title", (24, 15, 476, 45), connected, "SMC-PAD Pocket guide",
        size=36, text_colour="ffe1eae3")
    add_pocket_arm(editor, handles, (39, 68, 195, 42), online)
    for state, label in enumerate(("Connected · control off", "Connected · control on")):
        add(f"Pocket connection status {state}", (241, 68, 267, 42), connected, label, size=19,
            visible=(*online, (handles["Pocket control"], state, 2)))
    add("Pocket offline status", (24, 68, 477, 42), connected, "Pocket disconnected",
        size=22, visible=offline)

    for index, title in enumerate(("Follow pads", "Stack", "Author", "Fixtures", "Looks", "Map", "Recorder")):
        row, col = divmod(index, 4)
        x, y = 39 + col * 113, 126 + row * 48
        for active in (False, True):
            add(f"Pocket topic {index} active {active}", (x, y, 106, 42),
                handles[f"Pocket guide pick {index}"], title, "Toggle Switch",
                visible=((selection, index, 7),) if active else (), size=19, centered=True,
                background="ff23463a" if active else "ff202a25",
                text_colour="ff72dec2" if active else "ffe1eae3")
            definitions[-1]["value"]["componentsData"][0]["bounds"]["bounds"] = "4 0 98 42"

    topics = (
        ("Stack", "Tap a lit block pad to select it.",
         "PAD 4 goes to the next page when lit.", "Hold Shift for the previous page."),
        ("Author", "Move with the violet cross.",
         "Edit + Up lifts the input. Down inserts below.",
         "Edit + center exchanges the block.",
         "Red Remove + center deletes. PAD 2 undoes.",
         "PAD 7 opens Properties. PAD 3 goes back."),
        ("Fixtures", "Tap a fixture pad to focus its stack.",
         "Shift + fixture marks a Look target.", "Shift + PAD 3 clears the targets."),
        ("Looks", "Tap a filled pad to recall its slot.",
         "PAD 2 switches Look and Stack preset.",
         "Shift + slot captures. Repeat to replace.", "PAD 3 undoes the last recall."),
        ("Map parameters", "Choose a property in Stack.",
         "Shift + destination pad maps the property.",
         "Hold a mapped pad. Move the MiniLab",
         "mod strip or pitch strip to change it.",
         "PAD 3 returns to Author when shown."),
        ("Recorder", "PAD 2 starts a take. PAD 3 stops.",
         "Shift + PAD 2 drops a marker.",
         "Set a destination in Schéma Recorder."),
        ("Block picker", "Top row selects the block category.",
         "PAD 12 opens subcategories.",
         "Tap a named block to apply the edit.",
         "PAD 4 pages when lit. PAD 3 cancels."),
        ("Subcategories", "Tap a named subcategory to filter.",
         "PAD 4 pages when lit. Shift goes back.",
         "PAD 3 returns to the block list."),
        ("Properties", "Left/right chooses a property.",
         "Up/down moves 5% of the full numeric range.",
         "Hold Shift for 1%. Choices move one step.",
         "Press center, then tap a pad to map it.",
         "PAD 3 returns to the block cross."),
    )
    for index, (title, *lines) in enumerate(topics):
        visible = ((topic, index, len(topics)),)
        add(f"Pocket help {index} heading", (24, 231, 490, 42), topic, title,
            visible=visible, size=28, text_colour="ffe1eae3")
        for line, text in enumerate(lines):
            add(f"Pocket help {index} line {line}", (24, 278 + line * 32, 490, 30), topic, text,
                visible=visible, size=20, text_colour="ffcadacf")

    add("Pocket mode keys heading", (24, 454, 476, 33), connected, "Mode keys · Tap / Shift + tap",
        size=23, text_colour="ffe1eae3")
    for row, line in enumerate(("Hold bottom-left PAD 1 for Shift.",
                                "PAD 16     Stack  /  Author",
                                "PAD 12     Fixtures  /  Looks",
                                "PAD 8       Map  /  Recorder")):
        add(f"Pocket mode key guide {row}", (24, 489 + row * 29, 476, 29), connected, line,
            size=19, text_colour="ffb9cabe")

    add("Pocket current mode", (522, 18, 333, 45), handles["Pocket accessory mode"], visible=online, size=30)
    add("Pocket current context", (848, 20, 405, 42), handles["Pocket guide detail"], visible=online, size=23)
    add("Pocket current action", (522, 581, 713, 40), handles["Pocket action"], visible=online, size=23)
    for row, line in enumerate(("Connect the SMC-PAD Pocket",
                                "Pair in MPC MIDI preferences or use USB MIDI.",
                                "Turn on Pocket control when the pads appear.",
                                "Use the guide topics to review the controls.")):
        add(f"Pocket offline setup {row}", (542, 181 + row * 55, 681, 49), connected, line,
            visible=offline, size=32 if row == 0 else 24, text_colour="ffe1eae3")
    pocket_grid(editor, handles, (541, 69, 168, 120, 9), "Full", full=True)
    return tab


def add_pocket_arm(editor, handles, bounds, visible=()):
    arm = handles["Pocket control"]
    for enabled, label in enumerate(("Pocket control off", "Pocket control on")):
        editor.add(f"{label} {bounds[0]} {bounds[1]}", bounds, arm, label, "Toggle Switch",
                   visible=(*visible, (arm, enabled, 2)), size=20, centered=True)


def stack_tab(tab):
    controls = tab["componentDefinition"]["componentsData"]
    master_bounds = controls[0]["bounds"]
    controls.clear()
    tab["qlinkBoundsData"] = ["786 8 464 600"]
    grid_art(folder)
    card_grid_art(folder, fonts, DETAIL)
    card_grid_art(folder, fonts, OVERVIEW)
    card_grid_art(folder, fonts, COMPACT)
    stack_controls_art(folder, fonts)
    params = json.loads((folder.parent.parent / "params.json").read_text(encoding="utf-8"))["params"]
    handles = {param["name"]: param["index"] for param in params}
    overview_handle = handles["Overview"]
    presets = [name.rsplit(" ", 1)[1] for name in handles if name.startswith("Color preset ")]
    color_controls_art(presets)

    editor = StackSkin(controls, definitions, master_bounds)
    add, artwork, timeline = editor.add, editor.artwork, editor.timeline

    controls.append(artwork("Stack canvas", "0 0 1280 628", "schema-grid.png"))
    add("Live feedback", (574, 18, 154, 50), 74, action="Toggle Switch")
    detail_only = ((overview_handle, 0, 3),)
    overview_only = ((overview_handle, 1, 3),)
    compact_only = ((overview_handle, 2, 3),)
    editor.zoom_controls(handles)
    fixture = handles["Fixture"]
    fixture_picker = handles["Stack fixture picker"]
    picker_closed = (fixture_picker, 0, 2)
    master = ((handles["Role"], 0, 9),)
    driver_scope = handles["Driver scope"]
    driver_panel = handles["Driver panel"]
    driver_normal = (driver_panel, 0, 4)
    driver_visible = (*master, (driver_scope, 1, 2))
    add("Stack fixture", (412, 18, 158, 50), fixture_picker, action="Toggle Switch",
        visible=(*master, (driver_scope, 0, 2), (171, 1, 2), (handles["Macro mapping editor"], 0, 2)),
        label_source=fixture, size=23.0)
    add("Driver breadcrumb", (279, 18, 290, 50), handles["Driver breadcrumb"], action="Toggle Switch",
        visible=driver_visible, size=20, text_colour="ffc4a6f3")
    add("Driver target", (236, 594, 243, 34), handles["Driver target"], visible=driver_visible, size=20,
        text_colour="ffc4a6f3")
    add("Driver range", (483, 594, 245, 34), handles["Driver output range"], action="Toggle Switch",
        visible=(*driver_visible, driver_normal, (handles["Macro mapping editor"], 0, 2)),
        size=19, text_colour="ffc4a6f3")

    def grid_parameter(base, extension, cell):
        return base + cell if cell < 6 else extension + cell - 6

    def peek(grid, name, visible):
        for row, side in enumerate(("above", "below")):
            top, bottom = grid.peek_slice(side)
            card_y = grid.first_y + (-1 if row == 0 else grid.rows) * grid.row_pitch
            for column in range(grid.columns):
                index = row * grid.columns + column
                width_handle = handles[f"{name} peek span {index}"]
                body_handle = handles[f"{name} peek shell {index}"]
                for span in range(1, grid.columns - column + 1):
                    bounds = (STACK_LEFT + column * grid.column_pitch, card_y + top,
                              grid.width(span), bottom - top)
                    add(f"{name} peek {side} {column}.{span}", bounds, body_handle,
                        visible=(*visible, (width_handle, span, grid.columns + 1)),
                        strip=(f"schema-{grid.name}-{span}-peek-{side}.png", body_handle, 32))

    peek(DETAIL, "Detail", detail_only)
    peek(OVERVIEW, "Overview", overview_only)
    peek(COMPACT, "Compact", compact_only)

    seams = []
    slot = 0
    for cell in range(DETAIL.columns * DETAIL.rows):
        row, column = divmod(cell, DETAIL.columns)
        hit = grid_parameter(40, 95, cell)
        art = (grid_parameter(46, 98, cell), grid_parameter(52, 101, cell), 295 + cell)
        activity = grid_parameter(75, 104, cell)
        for span in range(1, DETAIL.columns - column + 1):
            x, y = STACK_LEFT + column * DETAIL.column_pitch, DETAIL.first_y + row * DETAIL.row_pitch
            editor.card(DETAIL, cell, span, hit, art, (*detail_only, (135 + slot, 1, 2)),
                        activity=activity, values=range(231 + cell * 3, 234 + cell * 3),
                        clipped=handles[f"Detail edge {cell}"])
            for position in range(2 * span - 1):
                seams.append((slot, position, x + DETAIL.connector_x(position) - 32, y + 116))
            slot += 1
    for slot, position, x, y in seams:
        add(f"Insert at {slot} {position}", (x, y, 64, 50), 65, action="Toggle Switch",
            visible=(*detail_only, (153 + slot, position + 1, DETAIL.socket_states), (171, 1, 2), picker_closed),
            image="schema-insert-seam.png")

    editor.overview_cards(OVERVIEW, "Overview", handles, overview_only)
    editor.overview_cards(COMPACT, "Compact", handles, compact_only)

    for edge, (name, x, y) in enumerate((("More left", 10, 260), ("More right", 730, 260),
                                         ("More inputs", 363, 19), ("More outputs", 363, 542))):
        add(name, (x, y, 44, 48), 122 + edge, action="Toggle Switch",
            visible=((126 + edge, 1, 2),), image=f"schema-edge-{edge}.png")
    pocket = handles["Pocket parameter mode"]
    pocket_arm = handles["Pocket control"]
    pocket_learn = handles["Map next Pocket pad"]
    connected = handles["Pocket connected"]
    add("Earlier", (58, 535, 282, 57), 38, "Previous block", "Toggle Switch",
        visible=((pocket, 0, 3), (connected, 0, 2)))
    add("Earlier with Pocket", (58, 535, 282, 57), 38, "Previous block", "Toggle Switch",
        visible=((connected, 1, 2),))
    add("Later", (436, 535, 284, 57), 39, "Next block", "Toggle Switch",
        visible=((pocket, 0, 3), (connected, 0, 2)))
    add("Later with Pocket", (436, 535, 197, 57), 39, "Next block", "Toggle Switch",
        visible=((connected, 1, 2),))
    for layout, width in ((1, 3), (2, 4)):
        for pad in range(3 * width):
            state = handles[f"Pocket pad {pad + 1}"]
            printed = 13 - 4 * (pad // width) + pad % width
            x = 58 + 55 * pad
            for frame, (fill, text) in enumerate((("ff202a25", "ffa0b2a6"),
                                                 ("ff4b3a62", "ffe1d4f3"),
                                                 ("ff23463a", "ff72dec2"))):
                add(f"Pocket slot {layout} {pad + 1} {frame}", (x, 535, 50, 57), state, str(printed),
                    visible=((pocket, layout, 3), (state, frame, 3), (connected, 0, 2)), size=21, centered=True,
                    background=fill, text_colour=text)
    for enabled, label in enumerate(("Pads", "Pads on")):
        add(label, (345, 535, 86, 57), handles["Pad editing"], label, "Toggle Switch",
            visible=((pocket, 0, 3), (handles["Pad editing"], enabled, 2), (connected, 0, 2)), size=21.0, centered=True)
        add(f"{label} with Pocket", (345, 535, 86, 57), handles["Pad editing"], label, "Toggle Switch",
            visible=((handles["Pad editing"], enabled, 2), (connected, 1, 2)), size=21.0, centered=True)
    for enabled, label in enumerate(("Pocket control", "Pocket control on")):
        add(label, (58, 594, 173, 32), pocket_arm, label, "Toggle Switch",
            visible=((pocket_arm, enabled, 2),), size=20, centered=True)
    for enabled, label in enumerate(("Map next pad", "Press a Pocket pad")):
        add(label, (238, 594, 173, 32), pocket_learn, label, "Toggle Switch",
            visible=((pocket_arm, 1, 2), (pocket_learn, enabled, 2), (driver_scope, 0, 2)),
            size=20, centered=True)
    add("Pocket mapping help", (421, 594, 345, 32), pocket_arm,
        "Hold pad + MiniLab strip to edit",
        visible=((pocket_arm, 1, 2), (connected, 0, 2), (driver_scope, 0, 2)), size=20)
    pocket_target = handles["Pocket picker target"]
    pocket_open = handles["Pocket picker open"]
    no_pocket_picker = (pocket_open, 0, 2)
    pocket_cursor(editor, handles)
    mode = handles["Macro mapping editor"]
    mapping_state = handles["Mapping state"]
    pane = ((171, 1, 2), (mode, 0, 2), driver_normal)
    pocket_guide = (*pane, (connected, 1, 2))
    add("Pocket mini action", (950, 19, 184, 34), handles["Pocket action"],
        visible=pocket_guide, size=20)
    pocket_grid(editor, handles, (1144, 14, 24, 24, 3), visible=((171, 1, 2),))
    editor.fold_control(handles, (*pane, (90, 0, 2), (94, 0, 2)), (796, 552, 162, 50))
    for grid, view in ((DETAIL, detail_only), (OVERVIEW, overview_only), (COMPACT, compact_only)):
        editor.input_marker(grid, handles["Selected input marker"], (*pane, *view))
    add("Selection heading", (796, 18, 444, 50), 62, "Selected block", visible=pane)
    add("Selection", (796, 70, 444, 60), 62, visible=(*pane, (connected, 0, 2)), size=48.0)
    add("Selection with Pocket", (796, 62, 348, 60), 62, visible=pocket_guide, size=43)
    add("Host tempo", (1047, 16, 193, 50), 181, visible=(*pane, (connected, 0, 2)), size=24.0)
    add("Host tempo with Pocket", (526, 594, 215, 32), 181,
        visible=(*pocket_guide, (driver_scope, 0, 2)), size=21)
    editable = (*pane, (83, 1, 2))
    moving = (*pane, (90, 1, 2))
    add("Property caption", (796, 134, 160, 46), 81, "Q2   Property", visible=pane)
    add("Property count", (932, 134, 83, 46), 133, visible=editable, size=21.0)
    add("Property next", (1004, 134, 236, 46), 85, "Next property", "Toggle Switch", visible=editable)
    timeline("Property timeline", 181, 133, 199, 134, 258, editable, fine_cursor=True, group_labels=True)
    add("Property name", (796, 229, 206, 50), 81, visible=pane, size=25.0)
    for state in (0, 1):
        direct = (*editable, (mapping_state, state, 5))
        for kind in (1, 2, 4):
            add(f"Editable property {kind}", (1004, 229, 136, 50), 178, action="Toggle Switch",
                visible=(*direct, (179, kind, 6)), activate_on_focus=True, label_source=82, size=26.0)
        add("Other discrete property", (1004, 229, 136, 50), 82, action="Q-Link",
            visible=(*direct, (179, 3, 6)), overlay="knob overlay", label_source=82, size=26.0)
        for kind in (1, 2, 3, 4):
            add(f"Value caption {kind}", (1140, 229, 100, 50), 82, "Q3",
                visible=(*direct, (179, kind, 6)), size=24.0)
        add("Numeric value", (814, 276, PROPERTY_RULER_WIDTH, PROPERTY_RULER_HEIGHT), 82,
            action="Q-Link", visible=(*direct, (179, 1, 6)), slider="wide")
        color_field = (*direct, (179, 5, 6))
        add("Current color hex", (1004, 229, 236, 50), 82, visible=color_field, size=28.0)
        add("Current color chip", (814, 279, 128, 36), handles["Current color swatch"],
            visible=color_field, strip=("schema-color-swatch.png", handles["Current color swatch"], 512))
        add("Edit color", (954, 273, 286, 48), 178, "Edit color", "Toggle Switch", visible=color_field)
    timeline("Value timeline", 276, 259, 262, 260, 261,
             (*editable, (handles["Choice timeline"], 1, 2)), group_labels=True)
    for state in (2, 3):
        driven = (*editable, (mapping_state, state, 5))
        add("Driven value", (1004, 229, 236, 50), 82, visible=driven, size=26.0)
    add("Bypass", (981, 326, 100, 39), 60, "Bypass", visible=pane)
    add("Bypass value", (1089, 326, 151, 39), 60, action="Toggle Switch", visible=pane)
    editor.slot(84, 86, pane)
    editor.commands(pane, (64, ()), (65, ()), (177, ()), (87, ((90, 0, 2),)),
                    (91, ((90, 0, 2),)), (88, ((90, 1, 2),)), (89, ((90, 1, 2),)))
    add("Move hint", (796, 557, 444, 42), 89, "Q1 parent  ·  Q4 input seam", visible=(*moving, (94, 0, 2)))
    editor.branch_undo(handles, (*pane, (90, 0, 2)))
    add("Edit rejected", (796, 557, 444, 42), 94, "Cannot edit at this block", visible=(*pane, (94, 1, 2)))
    for title, state in (("Drive manual property", 1), ("Open macro range", 2), ("Open custom range", 3)):
        add(title, (796, 325, 175, 40), handles["Open macro mapping"], None, "Toggle Switch",
            label_source=handles["Open macro mapping"],
            visible=(*pane, (mapping_state, state, 5), (90, 0, 2), (94, 0, 2)))
    for state in (2, 3):
        add(f"Property range {state}", (796, 275, 444, 45), handles["Property output range"],
            action="Toggle Switch", visible=(*pane, (mapping_state, state, 5)), size=22,
            text_colour="ffc4a6f3")
    editor.macro_mapping(handles, 81, 94, handles["Property position"], 82, driver=True)
    for panel, title in ((1, "Drive property"), (2, "Choose an audio Tap"), (3, "Clear driver?")):
        active = ((driver_panel, panel, 4),)
        add(title, (796, 18, 342, 64), driver_panel, title, visible=active, size=38)
        add(f"{title} property", (796, 85, 342, 50), 81, visible=active, size=26)
        add(f"{title} back", (796, 531, 220, 55), handles["Driver panel back"], "Back",
            "Toggle Switch", visible=active)
        if panel == 1:
            for i, (label, handle) in enumerate((("Macro", "Choose macro driver"),
                ("Audio tap", "Choose audio driver"), ("Custom stack", "Choose custom driver"))):
                add(f"Driver source {label}", (796, 157 + i * 66, 444, 55), handles[handle], label, "Toggle Switch",
                    visible=active, size=26)
            add("Restore cleared driver", (796, 366, 444, 55), handles["Undo macro clear"], "Undo clear",
                "Toggle Switch", visible=(*active, (handles["Mapping can undo"], 1, 2)), size=26)
        if panel == 2:
            for i in range(8):
                y, x = divmod(i, 2)
                name = f"Driver Tap {i + 1}"
                add(name, (796 + x * 225, 151 + y * 67, 217, 57), handles[name], f"Tap {i + 1} Peak",
                    "Toggle Switch", visible=active, size=25)
        if panel == 3:
            add("Clear driver hint", (796, 153, 444, 62), driver_panel,
                "Keep the current property value", visible=active, size=24)
            add("Confirm clear driver", (1021, 531, 219, 55), handles["Confirm clear driver"], "Clear",
                "Toggle Switch", visible=active)
    confirm = ((173, 1, 2),)
    add("Confirm heading", (796, 18, 444, 65), 91, "Delete block?", visible=confirm, size=42.0)
    add("Confirm block", (796, 104, 444, 61), 62, visible=confirm, size=36.0)
    add("Confirm hint", (796, 172, 444, 50), 91, "Its inputs stay in the stack", visible=confirm)
    add("Confirm delete", (796, 270, 215, 58), 92, "Delete", "Toggle Switch", visible=confirm)
    add("Cancel delete", (1021, 270, 219, 58), 93, "Cancel", "Toggle Switch", visible=confirm)
    for kind in (1, 2, 4):
        entry = ((182, kind, 6),)
        add(f"Entry title {kind}", (796, 18, 444, 65), 81, visible=entry, size=40.0)
        if kind == 1:
            add("Entry readout", (796, 87, 444, 57), 183, visible=entry, size=34.0)
            for row, keys in enumerate(((7, 8, 9), (4, 5, 6), (1, 2, 3), (10, 0, 11))):
                for col, key in enumerate(keys):
                    label = {10: "+/−", 11: "."}.get(key, str(key))
                    add(f"Entry key {key}", (796 + col * 151, 148 + row * 68, 141, 61), 184 + key,
                        label, "Toggle Switch", visible=entry, size=32.0, centered=True)
            add("Entry backspace", (796, 426, 141, 61), 196, "Erase", "Toggle Switch", visible=entry, centered=True)
            add("Entry apply", (1098, 426, 142, 61), 197, "Do it", "Toggle Switch", visible=entry, centered=True)
            add("Entry error", (796, 493, 444, 47), 94, "Value outside the allowed range",
                visible=(*entry, (94, 1, 2)), size=23.0)
        else:
            options = ("Off", "On") if kind == 2 else ("Sawtooth", "Triangle", "Sine")
            for key, label in enumerate(options):
                add(f"Entry choice {kind} {key}", (796, 122 + key * 76, 444, 66), 184 + key,
                    label, "Toggle Switch", visible=entry, size=32.0)
        add(f"Entry cancel {kind}", (796, 542, 444, 57), 198, "Cancel", "Toggle Switch", visible=entry)

    color_entry = ((182, 5, 6),)
    add("Color editor title", (796, 18, 444, 65), 81, visible=color_entry, size=40.0)
    add("Draft color swatch", (813, 93, 158, 44), handles["Draft color swatch"],
        visible=color_entry, strip=("schema-color-swatch.png", handles["Draft color swatch"], 512))
    add("Draft color hex", (985, 86, 255, 57), handles["Draft color hex"], visible=color_entry, size=31.0)
    for index, (channel, color) in enumerate((("Red", "fff7786c"), ("Green", "ff85df8f"),
                                               ("Blue", "ff85affe"), ("Alpha", "ffb9cabe"))):
        add(f"Adjust {channel}", (796, 160 + index * 62, 444, 52), handles[channel],
            action="Q-Link", visible=color_entry, size=23.0, slider="channel", slider_color=color)
    for index, hex_color in enumerate(presets):
        add(f"Preset {hex_color}", (801 + index * 55, 420, 50, 44), handles[f"Color preset {hex_color}"],
            action="Toggle Switch", visible=color_entry, image=f"schema-color-{hex_color[1:]}.png")
    add("Color error", (796, 476, 444, 45), 94, "Stack changed. Reopen the color editor.",
        visible=(*color_entry, (94, 1, 2)), size=22.0)
    add("Cancel color", (796, 542, 215, 57), 198, "Cancel", "Toggle Switch", visible=color_entry)
    add("Apply color", (1025, 542, 215, 57), 197, "Apply color", "Toggle Switch", visible=color_entry)

    available = ((172, 1, 2), no_pocket_picker)
    add("Picker title", (796, 15, 444, 59), 63, visible=available, size=42.0)
    editor.categories(range(107, 107 + len(CATEGORIES)), 111, available)
    subcategories = handles["Subcategory picker"]
    blocks = (*available, (subcategories, 0, 2))
    domains = (*available, (subcategories, 1, 2))
    add("Subcategory filter", (796, 147, 444, 45), handles["Subcategory filter"],
        action="Toggle Switch", visible=available, size=24.0)
    for row in range(5):
        add(f"Catalog {row}", (796, 202 + row * 61, 444, 55), 69 + row,
            action="Toggle Switch", visible=(*blocks, (117 + row, 1, 2)),
            size=29.0, detail=112 + row)
    for index in range(10):
        row, column = divmod(index, 2)
        add(f"Subcategory {index}", (796 + column * 224, 202 + row * 61, 220, 55),
            handles[f"Subcategory row {index}"], action="Toggle Switch",
            visible=(*domains, (handles[f"Subcategory available {index}"], 1, 2)), size=26.0)
    add("Previous page", (796, 518, 107, 55), 67, "Prev", "Toggle Switch",
        visible=(*available, (130, 1, 2)))
    add("Page number", (905, 519, 100, 54), 132, visible=available, size=24.0)
    add("Next page", (1008, 518, 100, 55), 68, "Next", "Toggle Switch",
        visible=(*available, (131, 1, 2)))
    add("Cancel picker", (1118, 518, 122, 55), 66, "Cancel", "Toggle Switch", visible=blocks)
    add("Back from subcategories", (1118, 518, 122, 55), 66, "Back", "Toggle Switch", visible=domains)

    pocket_picker = ((172, 1, 2), (pocket_open, 1, 2), (connected, 1, 2))
    destinations = ("Add input", "Insert below", "Exchange block", "Add on left", "Add on right", "Lift input")
    for target, title in enumerate(destinations, 1):
        visible = (*pocket_picker, (pocket_target, target, len(destinations) + 1))
        add(f"Pocket picker {title}", (796, 12, 223, 44), 63, title, visible=visible, size=34,
            text_colour="ffc4a6f3")
    add("Pocket picker block", (1019, 12, 229, 44), 62, visible=pocket_picker, size=28)
    add("Pocket picker page", (1047, 55, 193, 34), handles["Pocket guide detail"],
        visible=pocket_picker, size=23)
    for filtering, prompt in enumerate(("Press a pad to choose a block", "Choose a subcategory")):
        add(f"Pocket picker prompt {filtering}", (796, 55, 268, 34), 63, prompt,
            visible=(*pocket_picker, (subcategories, filtering, 2)), size=19)
    pocket_grid(editor, handles, (805, 96, 106, 97, 6), "Choose", full=True,
                visible=pocket_picker, center_labels=True)
    for filtering, label in enumerate(("Cancel", "Back")):
        add(f"Pocket picker {label}", (1099, 510, 149, 37), 66, label, "Toggle Switch",
            visible=(*pocket_picker, (subcategories, filtering, 2)), size=21, centered=True)
    pocket_input_seams(editor, handles)

    # Replace the inspector while choosing a fixture and keep the graph in view.
    for control in controls:
        bounds = control["bounds"]
        if int(bounds["bounds"].split()[0]) >= 777:
            bounds["version"] = 2
            bounds.setdefault("additionalInvalidatingHandles", []).append(
                f"IndexedEnabling/0/2/Parameter {fixture_picker}")
    opened = (*master, (fixture_picker, 1, 2))
    add("Stack fixture picker title", (796, 18, 444, 58), fixture, "Choose fixture", visible=opened, size=37)
    rows = [name for name in handles if name.startswith("Fixture row ")]
    for index in range(len(rows)):
        y = 85 + 55 * index
        available = (*opened, (handles[f"Fixture available {index}"], 1, 2))
        add(f"Stack choose fixture {index}", (832, y, 408, 50), handles[f"Fixture row {index}"],
            action="Toggle Switch", visible=available, size=24)
        add(f"Stack current fixture {index}", (796, y, 36, 50), fixture, "›",
            visible=(*available, (fixture, index, len(rows))), size=27, centered=True,
            text_colour="ff72dec2")
    add("Stack close fixture picker", (1090, 552, 150, 50), fixture_picker, "Back",
        action="Toggle Switch", visible=opened)



if session_probe:
    named_slider = deepcopy(entries["sliderWithFocus"])
    named_slider["key"] = "schemaNamedSlider"
    parts = named_slider["value"]["componentsData"]
    parts[1]["bounds"]["bounds"] = "15 53 248 41"
    parts[1]["componentData"]["data"].update(
        version=2, sliderType="ColourBar", direction="Horizontal",
        backgroundColour="ff121b17", outlineColour="ff526e5d", valueColour="ff72dec2", isBipolar=False,
    )
    for name, kind, rect, size, color in (
        ("name", "Name", "15 6 171 41", 21., "ffa0b2a6"),
        ("value", "Value", "190 6 73 41", 24., "ffe1eae3"),
    ):
        label = deepcopy(parts[1])
        label["bounds"]["bounds"] = rect
        label["componentData"].update(name=name, type="Label", data={
            "version": 1, "type": kind, "handleName": "Data",
            "textStyle": {"version": 1, "case": "Original", "colour": color,
                          "justification": "left verticallyCentred",
                          "font": {"version": 1, "name": "Titillium Web", "style": "Regular", "height": size}},
        })
        parts.append(label)
    definitions.append(named_slider)

tabs = tui["pageData"]["tabs"]
for tab in tabs:
    if session_probe and tab["tabName"] == "Stack":
        stack_tab(tab)
        continue
    if session_probe and tab["tabName"] == "Macros":
        params = json.loads((folder.parent.parent / "params.json").read_text(encoding="utf-8"))["params"]
        macro_tab(tab, folder, definitions, {param["name"]: param["index"] for param in params})
        continue
    controls = tab["componentDefinition"]["componentsData"]
    controls[:] = [component for component in controls
                   if not any(component["componentData"]["name"].startswith(f"{name} seg ")
                              for name in choices)]
    for component in controls:
        control = component["componentData"]
        name = control["name"]
        if session_probe and tab["tabName"] in ("Session", "Blocks", "Props", "MIDI"):
            if control["type"] == "sliderWithFocus":
                control["type"] = "schemaNamedSlider"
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
if session_probe:
    session = next(tab for tab in tabs if tab["tabName"] == "Session")
    controls = session["componentDefinition"]["componentsData"]
    bounds = {"version": 2, "acceptsHWFocus": "No", "showWhenDataModelInvalid": "Hide",
              "whenVisible": "Always", "boundsType": "Absolute", "additionalInvalidatingHandles": []}
    editor = StackSkin(controls, definitions, bounds)
    params = json.loads((folder.parent.parent / "params.json").read_text(encoding="utf-8"))["params"]
    handles = {param["name"]: param["index"] for param in params}
    master = ((handles["Role"], 0, 9),)
    midi = handles["MIDI I/O"]
    status = handles["MIDI I/O status"]
    for enabled, label in enumerate(("MIDI I/O Off", "MIDI I/O On")):
        editor.add(label, (38, 339, 208, 54), midi, label, "Toggle Switch",
                   visible=(*master, (midi, enabled, 2)), size=25)
    editor.add("MIDI port status", (264, 339, 596, 54), status, visible=master, size=25)
    if "Pocket connected" in handles:
        pocket = pocket_page(session, handles, bounds)
        tabs.insert(tabs.index(session) + 1, pocket)
        editor.add("Pocket page shortcut", (38, 407, 490, 42), handles["Pocket connected"],
                   "Press Session again for Pocket", size=22, visible=((handles["Pocket connected"], 1, 2),))
        pocket_grid(editor, handles, (1133, 510, 24, 24, 3), "Session")
    props = next(tab for tab in tabs if tab["tabName"] == "Props")
    macros = next(tab for tab in tabs if tab["tabName"] == "Macros")
    macro_original_key = macros["fnKeyIndex"]
    macros["fnKeyIndex"] = props["fnKeyIndex"]
    props["fnKeySubIndex"] = 1
    tabs.remove(macros)
    tabs.insert(tabs.index(props), macros)
    patch = next(tab for tab in tabs if tab["tabName"] == "Patch")
    scene = deepcopy(patch)
    scene["tabName"] = "Scene"
    scene["fnKeyIndex"] = macro_original_key
    tabs.insert(tabs.index(patch) + 1, scene)
    fixture_pages(scene, patch, folder, definitions, handles)
    if "Pocket connected" in handles:
        for view, rect in ((scene, (650, 2, 21, 21, 2)), (patch, (650, 516, 24, 24, 3))):
            controls = view["componentDefinition"]["componentsData"]
            pocket_grid(StackSkin(controls, definitions, bounds), handles, rect, view["tabName"])
skin_json = (json.dumps(tui, ensure_ascii=False, separators=(",", ":")) if session_probe
             else json.dumps(tui, ensure_ascii=False, indent=4))
if editor_probe:
    numeric_key = '"type": "NumericOverlay",'
    start = skin_json.index('"version": 1,', skin_json.index(numeric_key))
    skin_json = skin_json[:start] + '"version": 1, ' + skin_json[start:]
skin.write_text(skin_json + "\n", encoding="utf-8")
qlinks = folder / "Q-Links.json"
assignments = json.loads(qlinks.read_text(encoding="utf-8"))
if session_probe:
    stack_index = next(tab["fnKeyIndex"] + 1 for tab in tabs if tab["tabName"] == "Stack")
    stack_bank = stack_qlinks((174, 134, 82, 176))
    for entry in assignments["Screen Mode Q-Links"]["map"]:
        if entry["Tab"] == stack_index:
            entry["Bank Direction"] = "Column"
            entry["Q-Links"] = stack_bank.copy()
        elif entry["Tab"] == props["fnKeyIndex"] + 1:
            entry["SubTab"] = 2
        elif entry["Tab"] == macro_original_key + 1:
            entry["Tab"] = macros["fnKeyIndex"] + 1
    patch_index = patch["fnKeyIndex"] + 1
    stage_index = scene["fnKeyIndex"] + 1
    layer = assignments["Screen Mode Q-Links"]["map"]
    patch_assignment = next(entry for entry in layer if entry["Tab"] == patch_index)
    scene_assignment = deepcopy(patch_assignment)
    scene_assignment["Tab"] = stage_index
    for entry, names in (
        (patch_assignment, ("Fixture dial", "Patch model dial", "Patch pixels dial", "Patch DMX dial")),
        (scene_assignment, ("Fixture dial", "Stage axis", "Stage value dial", "Stage zoom")),
    ):
        entry["Q-Links"] = {f"Q-Link {number}": -1 for number in range(1, 17)}
        entry["Q-Links"].update({f"Q-Link {i + 13}": handles[name] for i, name in enumerate(names)})
    layer.append(scene_assignment)
    if "Pocket connected" in handles:
        layer.append({"Tab": session["fnKeyIndex"] + 1, "SubTab": 2,
                      "Bank Direction": "Column",
                      "Q-Links": {f"Q-Link {number}": -1 for number in range(1, 17)}})
    layer.sort(key=lambda entry: (entry["Tab"], entry["SubTab"]))
    assignments["Program Mode Q-Links"] = stack_bank
readout_indices = {index for index, _ in readouts.values()}
for mapping in [
    assignments["Program Mode Q-Links"],
    *(entry["Q-Links"] for entry in assignments["Screen Mode Q-Links"]["map"]),
]:
    for key, parameter in mapping.items():
        if parameter in readout_indices:
            mapping[key] = -1
qlinks.write_text(json.dumps(assignments, indent=4) + "\n", encoding="utf-8")
