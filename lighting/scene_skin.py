"""Native Scene and Patch pages for the Schéma Session Master."""

from PIL import Image, ImageDraw

from stack_skin import StackSkin


FIXTURES = 8
COLS, ROWS = 9, 5
TILE_W, TILE_H = 79, 63
PATCH_W, PATCH_H = 78, 20


def render_art(folder):
    for name in ("scene", "patch"):
        image = Image.new("RGB", (1280, 628), "#111716")
        draw = ImageDraw.Draw(image)
        draw.rounded_rectangle((18, 82, 773, 479 if name == "scene" else 305), 11,
                               fill="#151f1b", outline="#35463d", width=2)
        draw.rounded_rectangle((788, 22, 1256, 604), 12, fill="#202a25", outline="#35463d")
        if name == "scene":
            for y in range(98, 467, 16):
                for x in range(35, 762, 16):
                    draw.point((x, y), "#415349")
        image.save(folder / f"schema-{name}-page.png")

    tiles = Image.new("RGBA", (TILE_W, TILE_H * 33))
    draw = ImageDraw.Draw(tiles)
    for frame in range(1, 33):
        hue, level = divmod(frame - 1, 4)
        y = frame * TILE_H
        draw.rounded_rectangle((2, y + 2, TILE_W - 3, y + TILE_H - 3), 8, "#26352d", "#526e5d", width=2)
        tint = 49 + 48 * level
        rgb = tuple(tint if hue & bit else 28 for bit in (4, 2, 1))
        draw.rounded_rectangle((9, y + 7, TILE_W - 10, y + 15), 3, fill=rgb)
        if level:
            draw.rounded_rectangle((9, y + 51, 9 + level * 20, y + 55), 2, fill="#72dec2")
    tiles.save(folder / "schema-stage-level.png")

    focus = Image.new("RGBA", (TILE_W, TILE_H))
    ImageDraw.Draw(focus).rounded_rectangle((1, 1, TILE_W - 2, TILE_H - 2), 8, outline="#72dec2", width=3)
    focus.save(folder / "schema-stage-focus.png")
    drag = Image.new("RGBA", (TILE_W, TILE_H))
    ImageDraw.Draw(drag).rounded_rectangle((2, 2, TILE_W - 3, TILE_H - 3), 8,
                                           fill="#23463a", outline="#72dec2", width=3)
    drag.save(folder / "schema-stage-drag.png")
    model_row = Image.new("RGBA", (704, 47))
    ImageDraw.Draw(model_row).rounded_rectangle((1, 1, 702, 45), 7, outline="#72dec2", width=3)
    model_row.save(folder / "schema-model-row-selected.png")
    touch = Image.new("RGBA", (TILE_W, TILE_H))
    touch.save(folder / "schema-stage-touch.png")
    strip = Image.new("RGBA", (PATCH_W, PATCH_H * 256))
    draw = ImageDraw.Draw(strip)
    for mask in range(256):
        y = mask * PATCH_H
        for i in range(8):
            on = mask & (128 >> i)
            draw.rectangle((i * 9 + 2, y + 5, i * 9 + 8, y + 16),
                           fill="#72dec2" if on else "#2e4036")
    strip.save(folder / "schema-patch-channels.png")

    # Each 32-channel strip has one frame per contiguous range, plus an empty frame.
    draft = Image.new("RGBA", (336, 3 * 529))
    draw = ImageDraw.Draw(draft)
    frame = 1
    for start in range(32):
        for end in range(start + 1, 33):
            for channel in range(start, end):
                x = channel // 8 * 84 + (channel % 8) * 9 + 2
                draw.rectangle((x, frame * 3, x + 6, frame * 3 + 1), fill="#ffd583")
            frame += 1
    draft.save(folder / "schema-patch-draft.png")


def fixture_pages(scene, patch, folder, definitions, handles):
    render_art(folder)
    bounds = {"version": 2, "acceptsHWFocus": "No", "showWhenDataModelInvalid": "Hide",
              "whenVisible": "Always", "boundsType": "Absolute", "additionalInvalidatingHandles": []}
    role = handles["Role"]
    master = ((role, 0, 9),)

    def make_editor(tab, name, visible=master):
        controls = tab["componentDefinition"]["componentsData"]
        controls.clear()
        editor = StackSkin(controls, definitions, bounds)
        controls.append(editor.artwork(f"{name} canvas", "0 0 1280 628", f"schema-{name.lower()}-page.png"))
        tab["qlinkBoundsData"] = ["0 0 0 0"] * 3 + ["788 22 468 582"]
        editor.add(f"{name} title", (24, 12, 245, 62), role, name, size=41, visible=visible)
        editor.add(f"{name} tap notice", (796, 90, 440, 45), role, "Open this tab on the lighting Master",
                   visible=((role, 1, 9),), size=22)
        return editor

    def fixture_rows(editor, name, top, visible=master):
        for index in range(FIXTURES):
            col, row = index % 2, index // 2
            x, y = 24 + col * 377, top + row * 31
            bounds = (x, y, 365, 30)
            fixture = handles[f"Fixture row {index}"]
            available = (*visible, (handles[f"Fixture available {index}"], 1, 2))
            editor.add(f"{name} choose fixture {index}", bounds, fixture, action="Toggle Switch",
                       visible=available, size=18)
            editor.add(f"{name} selected fixture {index}", bounds, fixture,
                       visible=(*available, (handles["Fixture"], index, FIXTURES)), size=18,
                       background="ff23463a", text_colour="ff72dec2")

    stage = make_editor(scene, "Scene")
    place = handles["Place on stage"]
    idle, placing = (*master, (place, 0, 2)), (*master, (place, 1, 2))
    stage.add("Stage graph preview", (272, 24, 300, 46), role, "Graph preview · universe 31001",
              visible=master, size=20)
    for cell in range(COLS * ROWS):
        col, row = cell % COLS, cell // COLS
        rect = (30 + col * 81, 94 + row * 76, TILE_W, TILE_H)
        level, hit = handles[f"Stage level {cell}"], handles[f"Stage tile {cell}"]
        stage.add(f"Stage level artwork {cell}", rect, level, visible=master,
                  strip=("schema-stage-level.png", level, 33))
        stage.add(f"Stage identity {cell}", rect, hit, visible=master, centered=True, size=20)
        stage.add(f"Stage outline {cell}", rect, hit,
                  visible=(*master, (handles["Stage selection"], cell + 1, COLS * ROWS + 1)),
                  image="schema-stage-focus.png")
    stage_width, stage_height = COLS * 81, ROWS * 76
    press = handles["Scene drag press"]
    x, y = handles["Scene drag X"], handles["Scene drag Y"]
    clear = {"version": 1, "colour": "00000000", "image": ""}
    definition = "schema_scene_gesture"
    definitions.append({"key": definition, "value": {
        "version": 2,
        "actions": [{"version": 1, "onAction": "Mouse Down", "handler": "Toggle Switch",
                     "handleName": "Data", "additionalData": ""}],
        "backgroundData": {"version": 1, "focussed": clear, "unfocussed": clear},
        "ignoreMousePresses": False, "disableCoarseDataWheel": True,
        "componentsData": [{
            "version": 2,
            "componentData": {"version": 1, "name": "Scene XY pad", "type": "XYPad", "data": {
                "version": 1, "xPositionHandle": f"ResetOnGestureEnd/Parameter {x}",
                "yPositionHandle": f"ResetOnGestureEnd/Parameter {y}", "image": "schema-stage-touch.png",
            }},
            "handle remapping": {"version": 1, "map": []},
            "bounds": {"version": 1, "acceptsHWFocus": "No", "showWhenDataModelInvalid": "Show",
                       "whenVisible": "Always", "boundsType": "Absolute",
                       "bounds": f"0 0 {stage_width} {stage_height}"},
        }],
    }})
    stage.controls.append({
        "version": 2,
        "componentData": {"version": 1, "name": "Scene drag surface", "type": definition,
                          "data": {"version": 1, "handleName": "Data"}},
        "handle remapping": {"version": 1, "map": [{"key": "Data", "value": f"Parameter {press}"}]},
        "bounds": {**bounds, "bounds": f"30 94 {stage_width} {stage_height}",
                   "additionalInvalidatingHandles": [
                       f"IndexedEnabling/{step}/{count}/Parameter {handle}" for handle, step, count in master
                   ]},
    })
    preview = handles["Scene drag preview"]
    fixture = handles["Scene drag fixture"]
    for cell in range(COLS * ROWS):
        col, row = cell % COLS, cell // COLS
        rect = (30 + col * 81, 94 + row * 76, TILE_W, TILE_H)
        hovering = (*idle, (preview, cell + 1, COLS * ROWS + 1))
        stage.add(f"Drag tile {cell}", rect, fixture, image="schema-stage-drag.png", visible=hovering)
        stage.add(f"Drag name {cell}", rect, fixture, visible=hovering, size=22, centered=True)
    fixture_rows(stage, "Scene", 482)
    stage.add("Scene fixture caption", (798, 37, 430, 43), role, "Q1   Fixture", size=24, visible=master)
    stage.add("Scene fixture name", (798, 83, 440, 58), handles["Fixture"], size=38, visible=master)
    stage.add("Scene patch readout", (798, 147, 440, 44), handles["Current patch"], visible=master, size=24)
    stage.add("Stage drag hint", (798, 209, 440, 37), role, "Drag a fixture to rearrange it",
              visible=idle, size=23)
    stage.add("Stage place open", (798, 246, 440, 56), place, "Move fixture on stage", "Toggle Switch",
              visible=idle, size=25)
    stage.add("Stage place hint", (798, 209, 440, 42), role, "Tap a cell to place · Q3 nudges", visible=placing, size=23)
    axis = handles["Stage axis"]
    for index, label in enumerate(("Q2   Axis  ·  X", "Q2   Axis  ·  Y")):
        stage.add(f"Stage axis {index}", (798, 257, 202, 46), axis, label, "Toggle Switch",
                  visible=(*placing, (axis, index, 2)), size=22)
    for col, label in enumerate(("Stage X", "Stage Y")):
        stage.add(f"{label} label", (798 + col * 215, 310, 203, 28), role, label, visible=placing, size=19)
        stage.numeric(f"{label} value", (798 + col * 215, 338, 203, 45), handles[label],
                      visible=placing, size=22)
    stage.add("Stage place apply", (798, 405, 213, 54), handles["Apply stage position"], "Apply position",
              "Toggle Switch", visible=placing, size=24)
    stage.add("Stage place cancel", (1020, 405, 218, 54), handles["Cancel stage position"], "Cancel",
              "Toggle Switch", visible=placing, size=24)
    stage.add("Stage zoom caption", (798, 474, 180, 47), role, "Q4   Zoom", visible=master, size=23)
    stage.add("Stage zoom control", (1004, 474, 234, 47), handles["Stage zoom"],
              action="Toggle Switch", visible=master, size=23)
    stage.add("Scene add fixture", (798, 536, 210, 50), handles["Add fixture"], "Add fixture",
              "Toggle Switch", visible=idle, size=23)
    stage.add("Scene status", (1008, 536, 235, 50), handles["Patch status"], visible=master, size=19)

    monitor = handles["Show DMX levels"]
    mode = handles["Fixture model mode"]
    entry = handles["Patch number target"]
    normal = (*master, (mode, 0, 3), (entry, 0, 7))
    model_picker = (*master, (mode, 1, 3))
    model_edit = (*master, (mode, 2, 3))
    addresses = make_editor(patch, "Patch", normal)
    occupancy = (*normal, (monitor, 0, 2))
    levels = (*normal, (monitor, 1, 2))
    for state, title in enumerate(("DMX levels", "Patch map")):
        addresses.add(f"DMX view {state}", (558, 24, 196, 42), monitor, title, "Toggle Switch",
                      visible=(*normal, (monitor, state, 2)), size=21)
    addresses.add("Patch universe", (262, 24, 281, 42), role, "Universe 31001",
                  visible=occupancy, size=22)
    for row in range(8):
        y = 95 + row * 25
        addresses.add(f"DMX row {row}", (17, y - 2, 105, 23), role, f"{1 + row * 64:03d}",
                      visible=occupancy, size=17)
        for col in range(8):
            bank = handles[f"Patch bank {row * 8 + col}"]
            addresses.add(f"DMX occupancy {row}.{col}", (78 + col * 84, y, PATCH_W, PATCH_H), bank,
                          visible=occupancy, strip=("schema-patch-channels.png", bank, 256))
        for col in range(2):
            draft = handles[f"Patch preview {row * 2 + col}"]
            addresses.add(f"DMX draft {row}.{col}", (78 + col * 336, y + 1, 336, 3), draft,
                          visible=occupancy, strip=("schema-patch-draft.png", draft, 529))
    addresses.add("DMX levels heading", (262, 24, 281, 42), role, "DMX output   ·   2 Hz",
                  visible=levels, size=22)
    page = handles["DMX level page"]
    for has_frame, text in enumerate(("No frame", "Output frame", "Graph preview · output inactive")):
        addresses.add(f"DMX frame state {has_frame}", (24, 85, 350, 36), role, text,
                      visible=(*levels, (handles["DMX frame available"], has_frame, 3)), size=19)
    for column in range(8):
        addresses.add(f"DMX level column {column}", (100 + 80 * column, 118, 74, 22),
                      role, f"+{column}", visible=levels, size=16, centered=True)
    for bank in range(8):
        window = (*levels, (page, bank, 8))
        start = 1 + bank * 64
        addresses.add(f"DMX window {bank}", (458, 85, 169, 36), role, f"{start:03d}–{start + 63:03d}",
                      visible=window, size=21, centered=True)
        for row in range(8):
            addresses.add(f"DMX address {bank}.{row}", (24, 143 + row * 19, 70, 18), role,
                          f"{start + row * 8:03d}", visible=window, size=17, centered=True)
    for direction, x in (("Previous", 394), ("Next", 634)):
        addresses.add(f"{direction} DMX window", (x, 85, 120 if x == 634 else 63, 36),
                      handles[f"{direction} DMX channels"], "Prev" if direction == "Previous" else "Next",
                      "Toggle Switch", visible=levels, size=18, centered=True)
    for cell in range(64):
        row, column = divmod(cell, 8)
        addresses.add(f"DMX output level {cell}", (100 + 80 * column, 143 + row * 19, 74, 18),
                      handles[f"DMX level {cell}"], visible=levels, size=17, centered=True,
                      background="ff25392f" if row % 2 == 0 else "ff202e27")
    addresses.add("Patch fixtures label", (24, 316, 230, 38), role, "Patched fixtures", visible=normal, size=24)
    addresses.add("Patch legend", (422, 316, 340, 38), role, "Mint occupied   ·   Gold draft",
                  visible=occupancy, size=18)
    fixture_rows(addresses, "Patch", 359, normal)
    delete_pending = handles["Fixture deletion pending"]
    editing = (*normal, (delete_pending, 0, 2))
    confirming = (*normal, (delete_pending, 1, 2))
    addresses.add("Patch add fixture", (24, 502, 211, 50), handles["Add fixture"], "Add fixture",
                  "Toggle Switch", visible=editing, size=23)
    addresses.add("Patch selected fixture", (798, 34, 440, 52), handles["Fixture"], visible=editing, size=34)
    addresses.add("Patch committed", (798, 90, 440, 42), handles["Current patch"], visible=editing, size=23)
    for i, (caption, parameter) in enumerate((("Q2   Model", "Model"), ("Q3   Pixels", "Pixels"),
                                               ("Q4   DMX start", "DMX start"))):
        y = 148 + i * 55
        addresses.add(f"Patch caption {i}", (798, y, 191, 47), role, caption, visible=editing, size=21)
        if i == 0:
            addresses.add("Patch model picker", (978, y, 260, 47), handles["Choose model"],
                          action="Toggle Switch", visible=editing, size=22, label_source=handles[parameter])
        else:
            for label, suffix, x in (("−", "down", 978), ("+", "up", 1085)):
                addresses.add(f"Patch {parameter} {suffix}", (x, y, 43, 47),
                              handles[f"Step {parameter} {suffix}"], label, "Toggle Switch",
                              visible=editing, centered=True, size=25)
            addresses.add(f"Patch {parameter} number", (1026, y, 54, 47),
                          handles[f"Enter {parameter}"], action="Toggle Switch", label_source=handles[parameter],
                          visible=editing, centered=True, size=22)
            addresses.add(f"Patch {parameter} scrub", (1133, y, 105, 47), handles[parameter],
                          action="Q-Link", visible=editing, slider="wide")
    addresses.add("Patch draft preview", (798, 310, 440, 43), handles["Patch draft"], visible=editing, size=25)
    addresses.add("Patch apply", (798, 360, 216, 51), handles["Set patch"], "Apply patch", "Toggle Switch",
                  visible=editing, size=24)
    addresses.add("Patch revert", (1022, 360, 216, 51), handles["Reset patch draft"], "Revert draft",
                  "Toggle Switch", visible=editing, size=24)
    addresses.add("Patch status text", (798, 420, 440, 35), handles["Patch status"], visible=editing, size=20)
    addresses.add("Art-Net destination heading", (798, 452, 270, 30), role, "Art-Net destination",
                  visible=editing, size=23, text_colour="ff72dec2")
    addresses.add("Art-Net destination scope", (1062, 452, 176, 30), role, "Session-wide",
                  visible=editing, size=19)
    addresses.add("Patch target readout", (798, 481, 440, 30), handles["Art-Net IP"], visible=editing, size=22)
    for i in range(4):
        name = f"IP {i + 1}"
        addresses.add(f"Patch IP octet {i}", (798 + i * 111, 514, 105, 34),
                      handles[f"Enter {name}"], action="Toggle Switch", label_source=handles[name],
                      visible=editing, centered=True, size=22)
    for i, (caption, parameter) in enumerate((("Apply Art-Net IP", "Apply IP"), ("Use SD default", "Use SD IP"))):
        addresses.add(f"Patch IP button {i}", (798 + i * 225, 553, 216, 42), handles[parameter],
                      caption, "Toggle Switch", visible=editing, size=21)
    addresses.add("Patch new model", (24, 559, 211, 45), handles["New fixture model"], "New model",
                  "Toggle Switch", visible=editing, size=22)
    addresses.add("Patch edit model", (246, 559, 208, 45), handles["Edit fixture model"], "Edit model",
                  "Toggle Switch", visible=editing, size=22)
    addresses.add("Patch delete fixture", (246, 502, 208, 50), handles["Delete fixture"], "Delete fixture",
                  "Toggle Switch", visible=(*editing, (handles["Can delete fixture"], 1, 2)), size=23)
    addresses.add("Patch delete heading", (798, 34, 440, 52), role, "Delete fixture?",
                  visible=confirming, size=34)
    addresses.add("Patch delete name", (798, 98, 440, 50), handles["Fixture"], visible=confirming, size=30)
    addresses.add("Patch delete detail", (798, 156, 440, 46), role, "Removes this fixture and its stacks",
                  visible=confirming, size=23)
    addresses.add("Patch delete cancel", (798, 235, 216, 54), handles["Cancel fixture deletion"],
                  "Cancel", "Toggle Switch", visible=confirming, size=24)
    addresses.add("Patch delete confirm", (1022, 235, 216, 54), handles["Confirm fixture deletion"],
                  "Delete fixture", "Toggle Switch", visible=confirming, size=24,
                  background="ff533332", text_colour="ffffd7cf")

    for target, title in enumerate(("Pixel count", "DMX start", "Art-Net IP · Octet 1",
                                    "Art-Net IP · Octet 2", "Art-Net IP · Octet 3", "Art-Net IP · Octet 4"), 1):
        show = (*master, (entry, target, 7))
        addresses.add(f"Patch entry title {target}", (798, 37, 440, 50), role, title, visible=show, size=32)
        addresses.add(f"Patch entry range {target}", (798, 103, 440, 35), role,
                      "Enter 1–512" if target <= 2 else "Enter 0–255", visible=show, size=22)
        addresses.add(f"Patch entry value {target}", (798, 145, 440, 68), handles["Patch number display"],
                      visible=show, size=38, centered=True, background="ff121b17")
        for position, key in enumerate(("7", "8", "9", "4", "5", "6", "1", "2", "3", "Cancel", "0", "Erase")):
            row, col = divmod(position, 3)
            addresses.add(f"Patch entry {target} {key}", (798 + col * 148, 227 + row * 69, 140, 61),
                          handles[f"Patch number {key}"], key, "Toggle Switch",
                          visible=show, centered=True, size=25)
        addresses.add(f"Patch entry submit {target}", (798, 513, 440, 66), handles["Patch number Done"],
                      "Done", "Toggle Switch", visible=show, centered=True, size=28,
                      background="ff23463a", text_colour="ff72dec2")

    model_panel(addresses, handles, role, model_picker, model_edit)


def model_panel(editor, handles, role, picker, editing):
    editor.add("Models heading", (25, 14, 530, 58), handles["Model editor title"], visible=picker, size=34)
    editor.add("Channel editor heading", (25, 14, 530, 58), role, "Fixture model · DMX channels",
               visible=editing, size=34)
    for mode in (picker, editing):
        editor.add(f"Page label {len(mode)} {mode[-1][1]}", (498, 496, 97, 48), handles["Model list page"],
                   visible=mode, size=21, centered=True)
        for direction, x in (("Previous", 402), ("Next", 602)):
            editor.add(f"{direction} {mode[-1][1]} page", (x, 496, 90, 48), handles[f"{direction} model page"],
                       "‹" if direction == "Previous" else "›", "Toggle Switch", visible=mode, size=26, centered=True)
        for row in range(7):
            y = 89 + row * 55
            present = (*mode, (handles[f"Model row available {row}"], 1, 2))
            editor.add(f"Select model row {mode[-1][1]} {row}", (26, y, 704, 47), handles[f"Model row {row}"],
                       action="Toggle Switch", visible=present, size=24, background="ff26382e")
            editor.add(f"Selected model row {mode[-1][1]} {row}", (26, y, 704, 47), role,
                       visible=(*present, (handles["Model selected row"], row + 1, 8)),
                       image="schema-model-row-selected.png")
    for mode, label in ((picker, "Back to Patch"), (editing, "Cancel")):
        editor.add(f"Close {label}", (1024, 539, 214, 53), handles["Close model view"], label,
                   "Toggle Switch", visible=mode, size=24)
    editor.add("Picker help", (810, 101, 418, 48), role, "Choose a built-in or project model", visible=picker, size=23)
    editor.add("Model name caption", (810, 38, 418, 38), role, "Model name", visible=editing, size=21)
    editor.add("Model name display", (810, 75, 418, 49), handles["Model editor title"],
               visible=editing, size=25, background="ff26382e")
    editor.add("Channel source caption", (810, 145, 418, 32), role, "Channel function", visible=editing, size=21)
    for label, name, x in (("‹", "Previous", 810), ("›", "Next", 1173)):
        editor.add(f"{name} DMX function", (x, 178, 55, 47), handles[f"{name} channel function"],
                   label, "Toggle Switch", visible=editing, size=26, centered=True)
    editor.add("Channel source selection", (873, 178, 292, 47), handles["DMX channel function"],
               visible=editing, size=24, centered=True, background="ff26382e")
    sources = handles["DMX channel function"]
    for option in range(12):
        show = (*editing, (sources, option, 12))
        if option == 10:
            fields = (("Constant", "DMX channel constant", 810, 418),)
        else:
            fields = (("Minimum", "DMX channel minimum", 810, 202),
                      ("Maximum", "DMX channel maximum", 1027, 202))
        for caption, parameter, x, width in fields:
            editor.add(f"Model {option} {caption}", (x, 245, width, 30), role, caption, visible=show, size=20)
            editor.numeric(f"Edit model {option} {caption}", (x, 275, width, 45), handles[parameter],
                           visible=show, size=22)
    for index, label in enumerate(("Coarse byte", "Fine byte")):
        fine = handles["DMX fine channel"]
        editor.add(f"Model fine byte {index}", (810, 333, 418, 47), fine, label,
                   "Toggle Switch", visible=(*editing, (fine, index, 2)), size=23)
    for label, param, x, y, width in (
        ("+ Add channel", "Add model channel", 26, 496, 337),
        ("Move up", "Move model channel up", 810, 391, 199),
        ("Move down", "Move model channel down", 1027, 391, 202),
        ("Remove channel", "Remove model channel", 810, 448, 418),
        ("Save model", "Save fixture model", 798, 539, 214),
    ):
        editor.add(label, (x, y, width, 48), handles[param], label, "Toggle Switch", visible=editing, size=23,
                   background="ff23463a" if param == "Save fixture model" else "ff26382e")
    editor.add("Model status text", (26, 551, 668, 48), handles["Patch status"], visible=editing, size=22)
