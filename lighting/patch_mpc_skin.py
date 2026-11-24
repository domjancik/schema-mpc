"""Put captions on the segment images used by the Key 37 skin."""

from copy import deepcopy
from dataclasses import dataclass
import json
import os
from pathlib import Path
import sys
from math import cos, sin, tau
from PIL import Image, ImageChops, ImageDraw, ImageFilter, ImageFont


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
        "Fixture": ("Fixture A", "Fixture B"),
        "Insert": ("Idle", "Add", "Wrap"),
        "Reorder": ("Idle", "Up", "Down"),
        "Browse": ("Idle", "Prev", "Next"),
        "Remove": ("Idle", "Delete"),
        "Range": ("1", "10", "100", "1000"),
        "Set property": ("Idle", "Set"),
        "Set patch": ("Idle", "Set"),
        "Model": ("Dimmer", "RGB", "RGBW", "Custom"),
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


PROPERTY_RULER_WIDTH = 417
PROPERTY_RULER_HEIGHT = 44
PROPERTY_RULER_MARGIN = 4
PROPERTY_CURSOR_STEPS = 208
PROPERTY_CURSOR_HEIGHT = 8


def property_cuts(count):
    usable_width = PROPERTY_RULER_WIDTH - 2 * PROPERTY_RULER_MARGIN
    return [PROPERTY_RULER_MARGIN + round(usable_width * i / count) for i in range(count + 1)]


@dataclass(frozen=True)
class CardGrid:
    name: str
    columns: int
    rows: int
    card_width: int
    column_pitch: int
    height: int
    row_pitch: int
    first_y: int
    top_height: int
    bottom_y: int
    peek_above: int
    peek_below: int

    @property
    def stud_masks(self):
        return [mask for mask in range(1 << (2 * self.columns - 1)) if not mask & (mask >> 1)]

    @property
    def socket_states(self):
        return 2 * self.columns

    def width(self, span):
        return self.card_width + (span - 1) * self.column_pitch

    def connector_x(self, position):
        return (self.card_width + position * self.column_pitch) // 2

    def peek_slice(self, side):
        return (self.row_pitch - self.peek_above, self.height) if side == "above" else (0, self.peek_below)


DETAIL = CardGrid("detail", 3, 3, 214, 224, 142, 130, 77, 28, 116, 9, 38)
OVERVIEW = CardGrid("overview", 4, 5, 158, 168, 92, 84, 84, 15, 76, 13, 24)
STACK_LEFT = 58
EDGE_TILE_WIDTH = 16


CATEGORIES = (
    ("Create", "#253f38", "#77a394"),
    ("Modify", "#383244", "#a58abb"),
    ("Combine", "#293e4b", "#6a9da2"),
    ("Other", "#343a32", "#a6ac87"),
)


def stack_controls_art():
    font = ImageFont.truetype(str(fonts), 16)
    for category, (label, fill, edge) in enumerate(CATEGORIES):
        strip = Image.new("RGBA", (105, 57 * len(CATEGORIES)))
        draw = ImageDraw.Draw(strip)
        for selected in range(len(CATEGORIES)):
            y = selected * 57
            current = category == selected
            ink = edge if current else "#a0b2a6"
            draw.rounded_rectangle((0, y + 1, 104, y + 55), radius=8,
                                   fill=fill if current else "#26332c", outline=edge if current else "#35463d",
                                   width=2 if current else 1)
            def stroke(points):
                draw.line([(x, y + offset) for x, offset in points], fill=ink, width=2, joint="curve")
            if category == 0:
                stroke(((50, 10), (50, 26)))
                stroke(((42, 18), (58, 18)))
            elif category == 1:
                stroke(((40, 21), (44, 21), (47, 13), (51, 24), (54, 16), (60, 16)))
            elif category == 2:
                stroke(((41, 11), (49, 19), (58, 19)))
                stroke(((41, 27), (49, 19)))
            else:
                for x in (44, 53):
                    for offset in (11, 20):
                        draw.rectangle((x, y + offset, x + 5, y + offset + 5), outline=ink)
            draw.text((52, y + 32), label, font=font, anchor="mt", fill="#e1eae3" if current else ink)
        strip.save(folder / f"schema-category-{category}.png")

    for direction, angle in enumerate((tau / 2, 0, -tau / 4, tau / 4)):
        art = Image.new("RGBA", (44, 48))
        draw = ImageDraw.Draw(art)
        draw.rounded_rectangle((1, 1, 42, 46), radius=9, fill="#202a25", outline="#526e5d")
        # Transform the same forward-facing chevron for all four edges.
        points = [(22 + x * cos(angle) - y * sin(angle), 24 + x * sin(angle) + y * cos(angle))
                  for x, y in ((-4, -7), (4, 0), (-4, 7))]
        draw.line(points, fill="#72dec2", width=3, joint="curve")
        art.save(folder / f"schema-edge-{direction}.png")


    ruler_width, ruler_height = PROPERTY_RULER_WIDTH, PROPERTY_RULER_HEIGHT
    margin = PROPERTY_RULER_MARGIN
    border_colors = ("#679a87", "#9f85b2")
    lane_colors = ("#243930", "#312c38")
    ticks = Image.new("RGBA", (ruler_width, ruler_height * 33))
    draw = ImageDraw.Draw(ticks)
    for count in range(1, 33):
        y = count * ruler_height
        draw.rounded_rectangle((0, y + 4, ruler_width - 1, y + 41), radius=5,
                               fill="#121b17", outline="#35463d")
        cuts = property_cuts(count)
        for zone, (left, right) in enumerate(zip(cuts, cuts[1:])):
            color = border_colors[zone % 2]
            draw.rectangle((left, y + 11, right - 1, y + 34), fill=lane_colors[zone % 2])
            draw.line((left, y + 11, right - 1, y + 11), fill=color, width=2)
            draw.line((left, y + 34, right - 1, y + 34), fill=color, width=2)
            draw.line((left, y + 10, left, y + 40), fill=color, width=2)
        draw.line((cuts[-1] - 1, y + 10, cuts[-1] - 1, y + 40),
                  fill=border_colors[(count - 1) % 2], width=2)
    ticks.save(folder / "schema-field-ticks.png")
    cursor = Image.new("RGBA", (ruler_width, ruler_height * 65))
    draw = ImageDraw.Draw(cursor)
    for position in range(65):
        x = margin + round((ruler_width - 1 - 2 * margin) * position / 64)
        y = position * ruler_height
        draw.polygon(((x - 5, y + 2), (x + 5, y + 2), (x, y + 8)), fill="#72dec2")
        draw.line((x - 5, y + 37, x + 5, y + 37), fill="#72dec2", width=2)
    cursor.save(folder / "schema-field-position.png")
    for filename, marker in (("schema-field-pointer.png", True), ("schema-field-dash.png", False)):
        artwork = Image.new("RGBA", (ruler_width, PROPERTY_CURSOR_HEIGHT * (PROPERTY_CURSOR_STEPS + 1)))
        draw = ImageDraw.Draw(artwork)
        for position in range(PROPERTY_CURSOR_STEPS + 1):
            x = margin + round((ruler_width - 1 - 2 * margin) * position / PROPERTY_CURSOR_STEPS)
            y = position * PROPERTY_CURSOR_HEIGHT
            if marker:
                draw.polygon(((x - 5, y + 1), (x + 5, y + 1), (x, y + 7)), fill="#72dec2")
            else:
                draw.line((x - 5, y + 1, x + 5, y + 1), fill="#72dec2", width=2)
        artwork.save(folder / filename)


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

def shell_mask(grid, width, studs=0, socket=0, clip=0):
    # Keep extra width outside the image when a viewport edge cuts the shell.
    padding = EDGE_TILE_WIDTH * 2
    shape = Image.new("L", (width * 2 + 2 * padding, grid.height * 2))
    mask = ImageDraw.Draw(shape)
    overview = grid == OVERVIEW
    radius = 16 if overview else 24
    tab = 16 if overview else 24
    mask.rounded_rectangle((padding + (-padding if clip & 1 else 4), 16 if overview else 24,
                            padding + width * 2 + (padding - 1 if clip & 2 else -5),
                            grid.height * 2 - 4), radius=radius, fill=255)
    for position in range(2 * grid.columns - 1):
        center = padding + 2 * grid.connector_x(position)
        if studs & (1 << position):
            mask.rounded_rectangle((center - tab, 4, center + tab, 30 if overview else 44),
                                   radius=8 if overview else 10, fill=255)
        if socket == position + 1:
            mask.rounded_rectangle((center - tab, (grid.height - (8 if overview else 12)) * 2,
                                    center + tab, grid.height * 2 + 10),
                                   radius=8 if overview else 10, fill=0)
    return shape


def shell_masks(shape, crop):
    return shape.crop(crop), tuple(shape.filter(ImageFilter.MinFilter(radius)).crop(crop) for radius in (5, 11))


def shell_frame(masks, body, outline_only=False):
    category, selected = divmod(body, 2)
    _, fill, edge = CATEGORIES[category]
    edge_mask, interior = masks
    frame = Image.new("RGBA", edge_mask.size)
    fill_mask = interior[selected]
    if outline_only:
        contour = ImageChops.subtract(edge_mask, fill_mask)
        frame.paste("#72dec2" if selected else edge, (0, 0), contour)
    else:
        frame.paste("#72dec2" if selected else edge, (0, 0), edge_mask)
        frame.paste(fill, (0, 0), fill_mask)
    return frame


def card_grid_art(grid):
    padding = EDGE_TILE_WIDTH * 2
    for span in range(1, grid.columns + 1):
        width = grid.width(span)
        prefix = f"schema-{grid.name}-{span}"
        sections = (
            ("studs", 0, grid.top_height, [(studs, 0) for studs in grid.stud_masks]),
            ("body", grid.top_height, grid.bottom_y, [(0, 0)]),
            ("socket", grid.bottom_y, grid.height, [(0, socket) for socket in range(grid.socket_states)]),
        )
        for piece, top, bottom, variants in sections:
            tile_height = bottom - top
            strip = Image.new("RGBA", (width, tile_height * len(variants) * 8))
            for variant, (studs, socket) in enumerate(variants):
                shape = shell_mask(grid, width, studs, socket)
                crop = (padding, top * 2, padding + width * 2, bottom * 2)
                masks = shell_masks(shape, crop)
                for body in range(8):
                    frame = shell_frame(masks, body)
                    if piece == "body" and grid == DETAIL:
                        label, _, edge = CATEGORIES[body // 2]
                        ImageDraw.Draw(frame).text((32, 6), label.upper(),
                                                   font=ImageFont.truetype(str(fonts), 30), fill=edge, anchor="lt")
                    frame = frame.resize((width, tile_height), Image.Resampling.LANCZOS)
                    strip.paste(frame, (0, (body * len(variants) + variant) * tile_height))
            strip.save(folder / f"{prefix}-{piece}.png")

        for side in ("above", "below"):
            top, bottom = grid.peek_slice(side)
            tile_height = bottom - top
            strip = Image.new("RGBA", (width, tile_height * 32))
            crop = (padding, top * 2, padding + width * 2, bottom * 2)
            for clip in range(4):
                masks = shell_masks(shell_mask(grid, width, clip=clip), crop)
                for body in range(8):
                    frame = shell_frame(masks, body, outline_only=True)
                    strip.paste(frame.resize((width, tile_height), Image.Resampling.LANCZOS),
                                (0, (clip * 8 + body) * tile_height))
            strip.save(folder / f"{prefix}-peek-{side}.png")

    # Blend square continuations over the rounded ends of horizontally cropped shells.
    # True studs and sockets are centered farther inside the frame than these tiles.
    for side, bit in (("left", 1), ("right", 2)):
        strip = Image.new("RGBA", (EDGE_TILE_WIDTH, grid.height * 25))
        offset = 0 if bit == 1 else grid.card_width - EDGE_TILE_WIDTH
        crop = (padding + offset * 2, 0, padding + (offset + EDGE_TILE_WIDTH) * 2, grid.height * 2)
        for clip in range(1, 4):
            if clip & bit:
                shape = shell_mask(grid, grid.card_width, clip=bit)
                masks = shell_masks(shape, crop)
                for body in range(8):
                    frame = shell_frame(masks, body)
                    strip.paste(frame.resize((EDGE_TILE_WIDTH, grid.height), Image.Resampling.LANCZOS),
                                (0, (1 + (clip - 1) * 8 + body) * grid.height))
        strip.save(folder / f"schema-{grid.name}-edge-{side}.png")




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


def stack_tab(tab):
    controls = tab["componentDefinition"]["componentsData"]
    master_bounds = controls[0]["bounds"]
    controls.clear()
    tab["qlinkBoundsData"] = ["0 0 0 0"] * 3 + ["786 8 464 600"]
    grid_art()
    card_grid_art(DETAIL)
    card_grid_art(OVERVIEW)
    stack_controls_art()
    params = json.loads((folder.parent.parent / "params.json").read_text(encoding="utf-8"))["params"]
    handles = {param["name"]: param["index"] for param in params}
    overview_handle = handles["Overview"]
    presets = [name.rsplit(" ", 1)[1] for name in handles if name.startswith("Color preset ")]
    color_controls_art(presets)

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
            image=None, size=29.0, activity=None, strip=None, detail=None, scrub=False,
            overlay=None, label_source=None, activate_on_focus=False, centered=False, card_values=None,
            cursor=None, card_grid=None, span=1, clipped=None, slider_color="ff72dec2"):
        colour = "fff1f3f4" if fixed is None else "ff92a8b1"
        text = {"version": 1, "textStyle": {
            "version": 1,
            "font": {"version": 1, "name": "Titillium Web", "style": "Regular", "height": size},
            "colour": colour,
            "justification": "horizontallyCentred verticallyCentred" if centered else "left verticallyCentred",
            "case": "Original",
        }, "type": "Text" if fixed is not None else "Value", "handleName": "Data"}
        if label_source is not None:
            text["handleName"] = "PropertyLabel"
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
        background = "ff26332c" if action and not art and not image and not scrub else "00000000"
        fill = {"version": 1, "colour": background, "image": image or ""}
        actions = [{"version": 1, "onAction": "Mouse Down", "handler": action,
                    "handleName": "Data", "additionalData": ""}] if action and not activate_on_focus else []
        if activate_on_focus:
            actions.extend({"version": 1, "onAction": event, "handler": action,
                            "handleName": "Data", "additionalData": ""}
                           for event in ("Double Click", "Enter Pressed"))
        if overlay:
            overlay_name = overlay
            for event in ("Double Click", "Enter Pressed"):
                actions.append({"version": 1, "onAction": event, "handler": "Show Overlay",
                                "handleName": "Data", "additionalData": overlay_name})
        children = [] if image or strip or scrub else [label]
        if art:
            grid = card_grid
            width = bounds[2]
            prefix = f"schema-{grid.name}-{span}"
            children[:0] = [
                artwork("studs", f"0 0 {width} {grid.top_height}",
                        f"{prefix}-studs.png", "Studs", len(grid.stud_masks) * 8),
                artwork("shell", f"0 {grid.top_height} {width} {grid.bottom_y - grid.top_height}",
                        f"{prefix}-body.png", "Body", 8),
                artwork("socket", f"0 {grid.bottom_y} {width} {grid.height - grid.bottom_y}",
                        f"{prefix}-socket.png", "Socket", grid.socket_states * 8),
            ]
            if clipped is not None:
                for side, x in (("left", 0), ("right", width - EDGE_TILE_WIDTH)):
                    children.insert(-1, artwork(f"Clipped {side}", f"{x} 0 {EDGE_TILE_WIDTH} {grid.height}",
                                               f"schema-{grid.name}-edge-{side}.png", "Clip", 25))
        if activity is not None:
            activity_bounds = "16 105 128 21" if card_grid == DETAIL else "14 62 100 16"
            children.append(artwork("Live output", activity_bounds, "schema-activity.png", "Activity", 38))
        if card_values is not None:
            label["bounds"]["bounds"] = f"18 54 {bounds[2] - 36} 30"
            width = min(bounds[2] - 96, 170)
            for row, y in enumerate((18, 39, 82)):
                value = deepcopy(label)
                value["bounds"]["bounds"] = f"{bounds[2] - width - 14} {y} {width} 22"
                value["componentData"]["name"] = f"value {row}"
                style = value["componentData"]["data"]["textStyle"]
                style["font"]["height"] = 20.0
                style["colour"] = "ffb9cabe"
                style["justification"] = "right verticallyCentred"
                value["componentData"]["data"]["handleName"] = f"CardValue{row}"
                children.append(value)
        if strip:
            asset, handle, frames = strip
            children.append(artwork(name, f"0 0 {bounds[2]} {bounds[3]}", asset, "Strip", frames))
        if cursor is not None:
            for marker, top, asset in (("Playhead", 1, "schema-field-pointer.png"),
                                       ("Playhead underline", 36, "schema-field-dash.png")):
                children.append(artwork(marker, f"0 {top} {bounds[2]} {PROPERTY_CURSOR_HEIGHT}",
                                        asset, "Cursor", PROPERTY_CURSOR_STEPS + 1))
        if detail is not None:
            label["bounds"]["bounds"] = f"18 2 {bounds[2] - 36} 32"
            context = deepcopy(label)
            context["bounds"]["bounds"] = f"18 32 {bounds[2] - 36} 22"
            context["componentData"]["data"]["handleName"] = "Detail"
            style = context["componentData"]["data"]["textStyle"]
            style["font"]["height"] = 20
            style["colour"] = "ffa0b2a6"
            children.append(context)
        if slider or scrub:
            if slider:
                label["bounds"]["bounds"] = "17 0 122 50"
            drag = deepcopy(label)
            drag["componentData"] = {"version": 1, "name": "edit", "type": "Slider", "data": {
                "version": 2, "sliderType": "ColourBar", "direction": "Horizontal",
                "backgroundColour": "ff121b17", "outlineColour": "ff526e5d",
                "valueColour": slider_color, "isBipolar": False, "handleName": "Data",
            }}
            if scrub:
                drag["bounds"]["bounds"] = f"{PROPERTY_RULER_MARGIN} 0 {bounds[2] - 2 * PROPERTY_RULER_MARGIN} {bounds[3]}"
                for color in ("backgroundColour", "outlineColour", "valueColour"):
                    drag["componentData"]["data"][color] = "00000000"
            elif slider == "wide":
                drag["bounds"]["bounds"] = f"4 10 {bounds[2] - 8} 26"
                children.remove(label)
            elif slider == "channel":
                drag["bounds"]["bounds"] = f"131 9 {bounds[2] - 143} 32"
            else:
                drag["bounds"]["bounds"] = "9 13 83 23" if bounds[2] < 140 else "143 13 83 23"
                if bounds[2] < 140:
                    children.remove(label)
            children.append(drag)
        definitions.append({"key": key, "value": {
            "version": 2, "actions": actions,
            "backgroundData": {"version": 1, "focussed": fill, "unfocussed": fill},
            "ignoreMousePresses": not bool(action), "disableCoarseDataWheel": False,
            "componentsData": children,
        }})
        mapping = [{"key": "Data", "value": f"Parameter {parameter}"}]
        if art:
            mapping.extend({"key": region, "value": f"Parameter {handle}"}
                           for region, handle in zip(("Body", "Studs", "Socket"), art))
        if clipped is not None:
            mapping.append({"key": "Clip", "value": f"Parameter {clipped}"})
        if activity is not None:
            mapping.append({"key": "Activity", "value": f"Parameter {activity}"})
        if card_values is not None:
            mapping.extend({"key": f"CardValue{row}", "value": f"Parameter {parameter}"}
                           for row, parameter in enumerate(card_values))
        if strip:
            mapping.append({"key": "Strip", "value": f"Parameter {handle}"})
        if cursor is not None:
            mapping.append({"key": "Cursor", "value": f"Parameter {cursor}"})
        if detail is not None:
            mapping.append({"key": "Detail", "value": f"Parameter {detail}"})
        if label_source is not None:
            mapping.append({"key": "PropertyLabel", "value": f"Parameter {label_source}"})
        geometry = {**master_bounds, "acceptsHWFocus": "Yes" if overlay or activate_on_focus else "No",
                    "bounds": " ".join(map(str, bounds))}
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
    add("Stack heading", (48, 18, 278, 50), 7, "Block stack")
    add("Live feedback", (574, 18, 154, 50), 74, action="Toggle Switch")
    detail_only = ((overview_handle, 0, 2),)
    overview_only = ((overview_handle, 1, 2),)
    add("Zoom out", (352, 18, 172, 50), overview_handle, "Zoom out", "Toggle Switch", visible=detail_only)
    add("Zoom in", (352, 18, 172, 50), overview_handle, "Zoom in", "Toggle Switch", visible=overview_only)

    def grid_parameter(base, extension, cell):
        return base + cell if cell < 6 else extension + cell - 6

    def timeline(name, y, count_handle, label_first, slider, cursor, visible, fine_cursor=False):
        ruler = (814, y, PROPERTY_RULER_WIDTH, PROPERTY_RULER_HEIGHT)
        add(f"{name} divisions", ruler, count_handle, visible=visible,
            strip=("schema-field-ticks.png", count_handle, 33))
        for count in range(1, 33):
            cuts = property_cuts(count)
            for index, (left, right) in enumerate(zip(cuts, cuts[1:])):
                width = right - left
                controls.append({
                    "version": 2,
                    "componentData": {"version": 1, "name": f"{name} zone {count}.{index}", "type": "Label",
                                      "data": {"version": 1, "type": "Value", "handleName": "Data",
                                               "textStyle": {"version": 1,
                                                             "font": {"version": 1, "name": "Titillium Web",
                                                                      "style": "Regular", "height": min(21, width * 0.45)},
                                                             "colour": "ffe1eae3",
                                                             "justification": "horizontallyCentred verticallyCentred",
                                                             "case": "Original"}}},
                    "handle remapping": {"version": 1, "map": [
                        {"key": "Data", "value": f"Parameter {label_first + index}"},
                    ]},
                    "bounds": {**master_bounds, "acceptsHWFocus": "No",
                               "bounds": f"{ruler[0] + left + 2} {ruler[1] + 10} {width - 4} 26",
                               "additionalInvalidatingHandles": [
                                   *master_bounds["additionalInvalidatingHandles"],
                                   *(f"IndexedEnabling/{step}/{steps}/Parameter {handle}"
                                     for handle, step, steps in (*visible, (count_handle, count, 33))),
                               ]},
                })
        if fine_cursor:
            add(name, ruler, slider, action="Q-Link", visible=visible, cursor=cursor, scrub=True)
        else:
            add(name, ruler, slider, action="Q-Link", visible=visible,
                strip=("schema-field-position.png", cursor, 65), scrub=True)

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

    seams = []
    slot = 0
    for cell in range(DETAIL.columns * DETAIL.rows):
        row, column = divmod(cell, DETAIL.columns)
        hit = grid_parameter(40, 95, cell)
        art = (grid_parameter(46, 98, cell), grid_parameter(52, 101, cell), 295 + cell)
        activity = grid_parameter(75, 104, cell)
        for span in range(1, DETAIL.columns - column + 1):
            x, y = STACK_LEFT + column * DETAIL.column_pitch, DETAIL.first_y + row * DETAIL.row_pitch
            add(f"Cell {cell} {span}", (x, y, DETAIL.width(span), DETAIL.height), hit, action="Toggle Switch",
                art=art, visible=(*detail_only, (135 + slot, 1, 2)), size=32.0, activity=activity,
                card_values=range(231 + cell * 3, 234 + cell * 3), card_grid=DETAIL, span=span,
                clipped=handles[f"Detail edge {cell}"])
            for position in range(2 * span - 1):
                seams.append((slot, position, x + DETAIL.connector_x(position) - 32, y + 116))
            slot += 1
    for slot, position, x, y in seams:
        add(f"Insert at {slot} {position}", (x, y, 64, 50), 65, action="Toggle Switch",
            visible=(*detail_only, (153 + slot, position + 1, DETAIL.socket_states), (171, 1, 2)),
            image="schema-insert-seam.png")

    for cell in range(OVERVIEW.columns * OVERVIEW.rows):
        row, column = divmod(cell, OVERVIEW.columns)
        hit = handles[f"Overview block {cell}"]
        art = tuple(handles[f"Overview {part} {cell}"] for part in ("body", "studs", "socket"))
        for span in range(1, OVERVIEW.columns - column + 1):
            x = STACK_LEFT + column * OVERVIEW.column_pitch
            y = OVERVIEW.first_y + row * OVERVIEW.row_pitch
            add(f"Overview cell {cell} {span}", (x, y, OVERVIEW.width(span), OVERVIEW.height),
                hit, action="Toggle Switch", art=art, size=22.0, centered=True,
                visible=(*overview_only, (handles[f"Overview span {cell}"], span, OVERVIEW.columns + 1)),
                activity=handles[f"Overview activity {cell}"], card_grid=OVERVIEW, span=span,
                clipped=handles[f"Overview edge {cell}"])

    for edge, (name, x, y) in enumerate((("More left", 10, 260), ("More right", 730, 260),
                                         ("More inputs", 10, 78), ("More outputs", 363, 542))):
        add(name, (x, y, 44, 48), 122 + edge, action="Toggle Switch",
            visible=((126 + edge, 1, 2),), image=f"schema-edge-{edge}.png")
    add("Earlier", (58, 535, 282, 57), 38, "Previous block", "Toggle Switch")
    add("Later", (436, 535, 284, 57), 39, "Next block", "Toggle Switch")
    pane = ((171, 1, 2),)
    add("Selection heading", (796, 18, 444, 50), 62, "Selected block", visible=pane)
    add("Selection", (796, 70, 444, 60), 62, visible=pane, size=48.0)
    add("Host tempo", (1047, 16, 193, 50), 181, visible=pane, size=24.0)
    editable = (*pane, (83, 1, 2))
    normal = (*pane, (90, 0, 2))
    moving = (*pane, (90, 1, 2))
    add("Property caption", (796, 134, 160, 46), 81, "Q2   Property", visible=pane)
    add("Property count", (932, 134, 83, 46), 133, visible=editable, size=21.0)
    add("Property next", (1004, 134, 236, 46), 85, "Next property", "Toggle Switch", visible=editable)
    timeline("Property timeline", 181, 133, 199, 134, 258, editable, fine_cursor=True)
    add("Property name", (796, 229, 206, 50), 81, visible=pane, size=25.0)
    for kind in (1, 2, 4):
        add(f"Editable property {kind}", (1004, 229, 136, 50), 178, action="Toggle Switch",
            visible=(*editable, (179, kind, 6)), activate_on_focus=True, label_source=82, size=26.0)
    add("Other discrete property", (1004, 229, 136, 50), 82, action="Q-Link",
        visible=(*editable, (179, 3, 6)), overlay="knob overlay", label_source=82, size=26.0)
    for kind in (1, 2, 3, 4):
        add(f"Value caption {kind}", (1140, 229, 100, 50), 82, "Q3",
            visible=(*editable, (179, kind, 6)), size=24.0)
    add("Numeric value", (814, 276, PROPERTY_RULER_WIDTH, PROPERTY_RULER_HEIGHT), 82,
        action="Q-Link", visible=(*editable, (179, 1, 6)), slider="wide")
    color_field = (*editable, (179, 5, 6))
    add("Current color hex", (1004, 229, 236, 50), 82, visible=color_field, size=28.0)
    add("Current color chip", (814, 279, 128, 36), handles["Current color swatch"],
        visible=color_field, strip=("schema-color-swatch.png", handles["Current color swatch"], 512))
    add("Edit color", (954, 273, 286, 48), 178, "Edit color", "Toggle Switch", visible=color_field)
    timeline("Value timeline", 276, 259, 262, 260, 261, (*editable, (294, 1, 2)))
    add("Bypass", (796, 326, 197, 39), 60, "Bypass", visible=pane)
    add("Bypass value", (1004, 326, 236, 39), 60, action="Toggle Switch", visible=pane)
    add("Slot label", (796, 370, 132, 46), 84, "Q4   Slot", visible=pane)
    add("Slot next", (1100, 370, 140, 46), 86, "Next slot", "Toggle Switch", visible=pane)
    add("Slot value", (910, 370, 183, 46), 84, visible=pane, size=21.0)
    add("Add input", (796, 428, 139, 54), 64, "Add input", "Toggle Switch", visible=pane, size=24.0)
    add("Insert below", (945, 428, 142, 54), 65, "Insert below", "Toggle Switch", visible=pane, size=24.0)
    add("Exchange", (1097, 428, 143, 54), 177, "Exchange", "Toggle Switch", visible=pane, size=24.0)
    add("Mark branch", (796, 494, 215, 54), 87, "Move branch", "Toggle Switch", visible=normal)
    add("Delete block", (1021, 494, 219, 54), 91, "Delete block", "Toggle Switch", visible=normal)
    add("Paste branch", (796, 494, 215, 54), 88, "Paste as input", "Toggle Switch", visible=moving)
    add("Cancel move", (1021, 494, 219, 54), 89, "Cancel move", "Toggle Switch", visible=moving)
    add("Move hint", (796, 557, 444, 42), 89, "Select the new parent", visible=(*moving, (94, 0, 2)))
    add("Edit rejected", (796, 557, 444, 42), 94, "Cannot edit at this block", visible=(*pane, (94, 1, 2)))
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

    available = ((172, 1, 2),)
    add("Picker title", (796, 15, 444, 59), 63, visible=available, size=42.0)
    for category in range(len(CATEGORIES)):
        add(f"Picker category {category}", (796 + category * 113, 81, 105, 57),
            107 + category, action="Toggle Switch", visible=available,
            strip=(f"schema-category-{category}.png", 111, len(CATEGORIES)))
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



def macro_tab(tab):
    controls = tab["componentDefinition"]["componentsData"]
    width, height = 280, 146
    canvas = Image.new("RGB", (1280, 628), "#111716")
    grid = ImageDraw.Draw(canvas)
    for y in range(11, 628, 20):
        for x in range(11, 1280, 20):
            grid.ellipse((x, y, x + 1, y + 1), fill="#35463d")
    canvas.save(folder / "schema-macros-grid.png")
    card = Image.new("RGBA", (width, height))
    ImageDraw.Draw(card).rounded_rectangle((1, 1, width - 2, height - 2), radius=12,
                                            fill="#202a25", outline="#526e5d", width=2)
    card.save(folder / "schema-macro-card.png")

    def child(name, widget, bounds, data):
        return {
            "version": 2,
            "componentData": {"version": 1, "name": name, "type": widget, "data": data},
            "handle remapping": {"version": 1, "map": []},
            "bounds": {"version": 1, "acceptsHWFocus": "No", "showWhenDataModelInvalid": "Show",
                       "whenVisible": "Always", "boundsType": "Absolute", "bounds": bounds},
        }

    def label(kind, size, color, alignment, bounds):
        return child(kind, "Label", bounds, {
            "version": 1, "type": kind, "handleName": "Data",
            "textStyle": {"version": 1, "font": {"version": 1, "name": "Titillium Web",
                                                 "style": "Regular", "height": size},
                          "colour": color, "justification": alignment, "case": "Original"},
        })

    definition = deepcopy(entries[controls[0]["componentData"]["type"]])
    definition["key"] = "schemaMacroCard"
    focus = definition["value"]["componentsData"][0]
    focus["bounds"]["bounds"] = f"0 0 {width} {height}"
    definition["value"]["componentsData"] = [
        child("Card", "Image", f"0 0 {width} {height}",
              {"version": 2, "imageType": "Regular", "colour": "0", "image": "schema-macro-card.png"}),
        focus,
        label("Name", 29, "ffe1eae3", "left verticallyCentred", "19 18 138 48"),
        label("Value", 29, "ff72dec2", "right verticallyCentred", "146 18 115 48"),
        child("Value bar", "Slider", "20 84 240 36", {
            "version": 2, "sliderType": "ColourBar", "direction": "Horizontal",
            "backgroundColour": "ff121b17", "outlineColour": "ff526e5d",
            "valueColour": "ff72dec2", "isBipolar": False, "handleName": "Data",
        }),
    ]
    definitions.append(definition)
    for index, control in enumerate(controls):
        row, col = divmod(index, 4)
        control["componentData"]["type"] = definition["key"]
        control["bounds"]["bounds"] = f"{50 + col * 300} {122 + row * 186} {width} {height}"
    tab["qlinkBoundsData"] = ["40 112 1200 166", "40 298 1200 166"]
    controls.insert(0, child("Grid", "Image", "0 0 1280 628", {
        "version": 2, "imageType": "Regular", "colour": "0", "image": "schema-macros-grid.png",
    }))


tabs = tui["pageData"]["tabs"]
for tab in tabs:
    if session_probe and tab["tabName"] == "Stack":
        stack_tab(tab)
        continue
    if session_probe and tab["tabName"] == "Macros":
        macro_tab(tab)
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
if session_probe:
    props = next(tab for tab in tabs if tab["tabName"] == "Props")
    macros = next(tab for tab in tabs if tab["tabName"] == "Macros")
    macro_original_key = macros["fnKeyIndex"]
    macros["fnKeyIndex"] = props["fnKeyIndex"]
    props["fnKeySubIndex"] = 1
    tabs.remove(macros)
    tabs.insert(tabs.index(props), macros)
skin_json = json.dumps(tui, ensure_ascii=False, indent=4)
if editor_probe:
    numeric_key = '"type": "NumericOverlay",'
    start = skin_json.index('"version": 1,', skin_json.index(numeric_key))
    skin_json = skin_json[:start] + '"version": 1, ' + skin_json[start:]
skin.write_text(skin_json + "\n", encoding="utf-8")
qlinks = folder / "Q-Links.json"
assignments = json.loads(qlinks.read_text(encoding="utf-8"))
if session_probe:
    stack_index = next(tab["fnKeyIndex"] + 1 for tab in tabs if tab["tabName"] == "Stack")
    for entry in assignments["Screen Mode Q-Links"]["map"]:
        if entry["Tab"] == stack_index:
            entry["Q-Links"] = {f"Q-Link {index}": -1 for index in range(1, 17)}
            entry["Q-Links"].update({"Q-Link 13": 174, "Q-Link 14": 134, "Q-Link 15": 82, "Q-Link 16": 176})
        elif entry["Tab"] == props["fnKeyIndex"] + 1:
            entry["SubTab"] = 2
        elif entry["Tab"] == macro_original_key + 1:
            entry["Tab"] = macros["fnKeyIndex"] + 1
readout_indices = {index for index, _ in readouts.values()}
for mapping in [
    assignments["Program Mode Q-Links"],
    *(entry["Q-Links"] for entry in assignments["Screen Mode Q-Links"]["map"]),
]:
    for key, parameter in mapping.items():
        if parameter in readout_indices:
            mapping[key] = -1
qlinks.write_text(json.dumps(assignments, indent=4) + "\n", encoding="utf-8")
