"""Native stack rendering shared by the MPC Audio and Lighting plugins."""

from copy import deepcopy
from dataclasses import dataclass
from math import cos, sin, tau

from PIL import Image, ImageChops, ImageDraw, ImageFilter, ImageFont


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

    @property
    def body_top(self):
        return 12 if self.name == "detail" else 8

    def width(self, span):
        return self.card_width + (span - 1) * self.column_pitch

    def connector_x(self, position):
        return (self.card_width + position * self.column_pitch) // 2

    def peek_slice(self, side):
        return (self.row_pitch - self.peek_above, self.height) if side == "above" else (0, self.peek_below)


DETAIL = CardGrid("detail", 3, 3, 214, 224, 142, 130, 77, 28, 116, 9, 38)
OVERVIEW = CardGrid("overview", 4, 5, 158, 168, 92, 84, 84, 15, 76, 13, 24)
COMPACT = CardGrid("compact", 6, 7, 106, 116, 65, 59, 84, 12, 53, 10, 18)
STACK_LEFT = 58
EDGE_TILE_WIDTH = 16


CATEGORIES = (
    ("Create", "#253f38", "#77a394"),
    ("Modify", "#383244", "#a58abb"),
    ("Combine", "#293e4b", "#6a9da2"),
    ("Other", "#343a32", "#a6ac87"),
)


def stack_controls_art(folder, fonts):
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
    lanes = Image.new("RGBA", (ruler_width, ruler_height * 8))
    base = ticks.crop((0, 8 * ruler_height, ruler_width, 9 * ruler_height))
    font = ImageFont.truetype(str(fonts), 19)
    cuts = property_cuts(8)
    for selected in range(8):
        frame = base.copy()
        draw_lane = ImageDraw.Draw(frame)
        for lane, (left, right) in enumerate(zip(cuts, cuts[1:])):
            active = lane == selected
            if active:
                draw_lane.rectangle((left + 1, 12, right - 2, 33), fill="#72dec2")
            draw_lane.text(((left + right) // 2, 22), str(lane + 1), font=font, anchor="mm",
                           fill="#111716" if active else "#e1eae3")
        lanes.paste(frame, (0, selected * ruler_height))
    lanes.save(folder / "schema-macro-lanes.png")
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


def grid_art(folder):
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
    input_marker_art(folder)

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

def input_marker_art(folder):
    for direction in ("gap", "left", "right"):
        image = Image.new("RGBA", (72, 48))
        draw = ImageDraw.Draw(image)
        draw.rounded_rectangle((9, 2, 62, 35), radius=10, fill="#72dec2", outline="#111716", width=3)
        draw.polygon(((27, 33), (44, 33), (36, 46)), fill="#72dec2")
        if direction == "gap":
            draw.line((28, 18, 44, 18), fill="#111716", width=3)
            draw.line((36, 10, 36, 26), fill="#111716", width=3)
        else:
            tip, tail = (28, 43) if direction == "left" else (44, 29)
            draw.line(((tail, 10), (tip, 18), (tail, 26)), fill="#111716", width=4, joint="curve")
        image.resize((36, 24), Image.Resampling.LANCZOS).save(folder / f"schema-input-{direction}.png")


def shell_mask(grid, width, studs=0, socket=0, clip=0):
    # Keep extra width outside the image when a viewport edge cuts the shell.
    padding = EDGE_TILE_WIDTH * 2
    shape = Image.new("L", (width * 2 + 2 * padding, grid.height * 2))
    mask = ImageDraw.Draw(shape)
    overview = grid != DETAIL
    radius = 16 if overview else 24
    tab = 16 if overview else 24
    mask.rounded_rectangle((padding + (-padding if clip & 1 else 4), 2 * grid.body_top,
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


def card_grid_art(folder, fonts, grid):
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
            compact_studs = grid == COMPACT and piece == "studs"
            strips = [Image.new("RGBA", (width, tile_height * len(variants) * (1 if compact_studs else 8)))
                      for _ in range(8 if compact_studs else 1)]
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
                    bank = body if compact_studs else 0
                    frame_index = variant if compact_studs else body * len(variants) + variant
                    strips[bank].paste(frame, (0, frame_index * tile_height))
            for bank, strip in enumerate(strips):
                suffix = f"-{bank}" if compact_studs else ""
                strip.save(folder / f"{prefix}-{piece}{suffix}.png")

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


class StackSkin:
    def __init__(self, controls, definitions, bounds):
        self.controls = controls
        self.definitions = definitions
        self.bounds = bounds

    @staticmethod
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

    def add(self, name, bounds, parameter, fixed=None, action=None, art=None, visible=(), slider=False,
            image=None, size=29.0, activity=None, strip=None, detail=None, scrub=False,
            overlay=None, label_source=None, activate_on_focus=False, centered=False, card_values=None,
            cursor=None, card_grid=None, span=1, clipped=None, slider_color="ff72dec2",
            export_badge=None, background=None, text_colour=None):
        colour = text_colour or ("fff1f3f4" if fixed is None else "ff92a8b1")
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
        inset = 4 if centered and bounds[2] < 90 else 18
        label = {
            "version": 2, "componentData": {"version": 1, "name": "label", "type": "Label", "data": text},
            "handle remapping": {"version": 1, "map": []},
            "bounds": {"version": 1, "acceptsHWFocus": "No", "showWhenDataModelInvalid": "Show",
                       "whenVisible": "Always", "boundsType": "Absolute",
                       "bounds": f"{inset} 0 {bounds[2] - 2 * inset} {bounds[3]}"},
        }
        key = "schemaStack" + name.replace(" ", "")
        background = background or ("ff26332c" if action and not art and not image and not scrub else "00000000")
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
            if grid == COMPACT:
                studs = []
                for bank in range(8):
                    tile = self.artwork(f"studs {bank}", f"0 0 {width} {grid.top_height}",
                                        f"{prefix}-studs-{bank}.png", "Studs", len(grid.stud_masks))
                    tile["bounds"].update(version=2, additionalInvalidatingHandles=[
                        f"IndexedEnabling/{bank}/8/Parameter {art[0]}"
                    ])
                    studs.append(tile)
            else:
                studs = [self.artwork("studs", f"0 0 {width} {grid.top_height}",
                                     f"{prefix}-studs.png", "Studs", len(grid.stud_masks) * 8)]
            children[:0] = [
                *studs,
                self.artwork("shell", f"0 {grid.top_height} {width} {grid.bottom_y - grid.top_height}",
                        f"{prefix}-body.png", "Body", 8),
                self.artwork("socket", f"0 {grid.bottom_y} {width} {grid.height - grid.bottom_y}",
                        f"{prefix}-socket.png", "Socket", grid.socket_states * 8),
            ]
            if grid == COMPACT:
                label["bounds"]["bounds"] = f"6 14 {width - 12} 25"
                label["componentData"]["data"]["textStyle"]["colour"] = "ffe1eae3"
            if clipped is not None:
                for side, x in (("left", 0), ("right", width - EDGE_TILE_WIDTH)):
                    children.insert(-1, self.artwork(f"Clipped {side}", f"{x} 0 {EDGE_TILE_WIDTH} {grid.height}",
                                               f"schema-{grid.name}-edge-{side}.png", "Clip", 25))
        if export_badge is not None:
            badge_y = {DETAIL: 100, OVERVIEW: 59, COMPACT: 41}[card_grid]
            children.append(self.artwork("Export badge", f"{bounds[2] - 53} {badge_y} 46 20",
                                         "schema-export-badge.png", "Export", 9))
        if activity is not None:
            activity_bounds = {DETAIL: "16 105 128 21", OVERVIEW: "14 62 84 16", COMPACT: "10 43 39 13"}[card_grid]
            children.append(self.artwork("Live output", activity_bounds, "schema-activity.png", "Activity", 38))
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
            children.append(self.artwork(name, f"0 0 {bounds[2]} {bounds[3]}", asset, "Strip", frames))
        if cursor is not None:
            for marker, top, asset in (("Playhead", 1, "schema-field-pointer.png"),
                                       ("Playhead underline", 36, "schema-field-dash.png")):
                children.append(self.artwork(marker, f"0 {top} {bounds[2]} {PROPERTY_CURSOR_HEIGHT}",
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
            elif slider == "inline":
                _, _, width, height = bounds
                label_width = 35 if width < 140 else 55
                label["bounds"]["bounds"] = f"8 0 {label_width} {height}"
                track_x = 14 + label_width
                drag["bounds"]["bounds"] = f"{track_x} 5 {width - track_x - 8} {height - 10}"
            elif slider == "channel":
                drag["bounds"]["bounds"] = f"131 9 {bounds[2] - 143} 32"
            else:
                drag["bounds"]["bounds"] = "9 13 83 23" if bounds[2] < 140 else "143 13 83 23"
                if bounds[2] < 140:
                    children.remove(label)
            children.append(drag)
        self.definitions.append({"key": key, "value": {
            "version": 2, "actions": actions,
            "backgroundData": {"version": 1, "focussed": fill, "unfocussed": fill},
            "ignoreMousePresses": not bool(action), "disableCoarseDataWheel": False,
            "componentsData": children,
        }})
        mapping = [{"key": "Data", "value": f"Parameter {parameter}"}]
        if art:
            mapping.extend({"key": region, "value": f"Parameter {handle}"}
                           for region, handle in zip(("Body", "Studs", "Socket"), art))
        if export_badge is not None:
            mapping.append({"key": "Export", "value": f"Parameter {export_badge}"})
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
        geometry = {**self.bounds, "acceptsHWFocus": "Yes" if overlay or activate_on_focus else "No",
                    "bounds": " ".join(map(str, bounds))}
        if visible:
            geometry["version"] = 2
            geometry["additionalInvalidatingHandles"] = [
                *self.bounds.get("additionalInvalidatingHandles", ()),
                *(f"IndexedEnabling/{step}/{count}/Parameter {handle}" for handle, step, count in visible),
            ]
        self.controls.append({
            "version": 2, "componentData": {"version": 1, "name": name, "type": key,
                                            "data": {"version": 1, "handleName": "Data"}},
            "handle remapping": {"version": 1, "map": mapping}, "bounds": geometry,
        })

    def numeric(self, name, bounds, parameter, *, visible=(), size=23):
        self.add(name, bounds, parameter, action="Q-Link", visible=visible, slider="inline",
                 overlay="knob overlay", size=size)

    def card(self, grid, cell, span, hit, art, visible, *, clipped=None, activity=None, values=None, export_badge=None):
        row, column = divmod(cell, grid.columns)
        x = STACK_LEFT + column * grid.column_pitch
        y = grid.first_y + row * grid.row_pitch
        name = f"{grid.name.title()} cell"
        self.add(f"{name} {cell} {span}", (x, y, grid.width(span), grid.height),
                 hit, action="Toggle Switch", art=art, size=22.0 if grid == COMPACT else 22.0 if grid == OVERVIEW else 32.0,
                 centered=grid != DETAIL, visible=visible, activity=activity, card_grid=grid, span=span,
                 card_values=values, clipped=clipped, export_badge=export_badge)

    def categories(self, actions, category_handle, visible):
        for category, action in enumerate(actions):
            self.add(f"Picker category {category}", (796 + category * 113, 81, 105, 57),
                     action, action="Toggle Switch", visible=visible,
                     strip=(f"schema-category-{category}.png", category_handle, len(CATEGORIES)))

    def zoom_controls(self, handles):
        level = handles["Overview"]
        for step, caption in enumerate(("Detail", "Overview", "Compact")):
            shown = ((level, step, 3),)
            self.add(f"Zoom level {step}", (108, 18, 106, 50), level, caption, visible=shown,
                     centered=True, size=21.0)
            for direction, x, available, glyph in (
                ("out", 48, step < 2, "−"), ("in", 220, step > 0, "+"),
            ):
                self.add(f"Zoom {direction} {step}", (x, 18, 54, 50), handles[f"Stack zoom {direction}"],
                         glyph, "Toggle Switch" if available else None, visible=shown, centered=True, size=28.0)

    def fold_control(self, handles, visible, bounds=(419, 18, 149, 50)):
        for state, title in ((1, "Fold branch"), (2, "Unfold branch")):
            self.add(title, bounds, handles["Fold selected branch"], title, "Toggle Switch",
                     visible=(*visible, (handles["Branch fold state"], state, 3)), size=20.0, centered=True)

    def overview_cards(self, grid, prefix, handles, visible, exports=False):
        for cell in range(grid.columns * grid.rows):
            hit = handles[f"{prefix} block {cell}"]
            art = tuple(handles[f"{prefix} {part} {cell}"] for part in ("body", "studs", "socket"))
            for span in range(1, grid.columns - cell % grid.columns + 1):
                self.card(grid, cell, span, hit, art,
                    (*visible, (handles[f"{prefix} span {cell}"], span, grid.columns + 1)),
                    activity=handles[f"{prefix} activity {cell}"], clipped=handles[f"{prefix} edge {cell}"],
                    export_badge=handles[f"Card export {cell}"] if exports else None)

    def input_marker(self, grid, handle, visible):
        # A row has its boundaries and centres, followed by two offscreen directions.
        edge = 2 * grid.columns
        states = 1 + COMPACT.rows * (2 * COMPACT.columns + 3)
        for row in range(grid.rows):
            y = grid.first_y + row * grid.row_pitch + grid.top_height // 2 - 23
            for position in range(edge + 3):
                direction = "gap"
                if position == edge + 1:
                    x, direction = STACK_LEFT + 9, "left"
                elif position == edge + 2:
                    x, direction = STACK_LEFT + grid.columns * grid.column_pitch - 16, "right"
                else:
                    x = STACK_LEFT + (position * grid.column_pitch - (grid.column_pitch - grid.card_width)) // 2
                frame = 1 + row * (edge + 3) + position
                self.add(f"Input marker {grid.name} {row} {position}", (x - 18, y, 36, 24), handle,
                         image=f"schema-input-{direction}.png",
                         visible=(*visible, (handle, frame, states)))

    def slot(self, position, next_slot, visible):
        self.add("Slot label", (796, 370, 132, 46), position, "Q4   Slot", visible=visible)
        self.add("Slot next", (1100, 370, 140, 46), next_slot, "Next slot", "Toggle Switch", visible=visible)
        self.add("Slot value", (910, 370, 183, 46), position, visible=visible, size=21.0)

    def commands(self, pane, attach, wrap, exchange, mark, remove, paste, cancel):
        for name, label, rect, handle, conditions in (
            ("Add input", "Add input", (796, 428, 139, 54), *attach),
            ("Insert below", "Insert below", (945, 428, 142, 54), *wrap),
            ("Exchange", "Exchange", (1097, 428, 143, 54), *exchange),
            ("Mark branch", "Move branch", (796, 494, 215, 54), *mark),
            ("Delete block", "Delete block", (1021, 494, 219, 54), *remove),
            ("Paste branch", "Place at seam", (796, 494, 215, 54), *paste),
            ("Cancel move", "Cancel move", (1021, 494, 219, 54), *cancel),
        ):
            self.add(name, rect, handle, label, "Toggle Switch", visible=(*pane, *conditions),
                     size=24.0 if rect[1] == 428 else 29.0)

    def macro_mapping(self, handles, heading, error, lane_input, start_input, *, driver=False):
        state = handles["Mapping state"]
        mode = handles["Macro mapping editor"]
        active = ((mode, 1, 2),)
        active += ((handles["Driver panel"], 0, 4), (handles["Property entry"], 0, 6)) if driver else ()
        lane_visible = (*active, (handles["Driver macro visible"], 1, 2)) if driver else active
        width = 342 if driver else 444
        self.add("Mapping heading", (796, 18, width, 64), heading, "Output range" if driver else "Macro mapping",
                 visible=active, size=40.0)
        target = handles["Driver mapping target"] if driver else heading
        self.add("Mapping property", (796, 86, width, 48), target, visible=active, size=30.0)
        lane = handles["Mapping lane"]
        self.add("Macro lane heading", (796, 139, 200, 34), lane, "Q2   Macro", visible=lane_visible)
        self.add("Macro lane value", (1000, 139, 240, 34), lane, visible=lane_visible)
        self.add("Macro lane ruler", (814, 175, PROPERTY_RULER_WIDTH, PROPERTY_RULER_HEIGHT),
                 lane_input, action="Q-Link", visible=lane_visible, scrub=True,
                 strip=("schema-macro-lanes.png", lane, 8))
        if driver:
            source = handles["Driver source level"]
            monitoring = (*active, (handles["Driver macro visible"], 0, 2))
            self.add("Driver source caption", (796, 139, 420, 34), source,
                     "Source level", visible=monitoring, size=22)
            self.add("Driver source meter", (814, 175, PROPERTY_RULER_WIDTH, PROPERTY_RULER_HEIGHT),
                     source, visible=monitoring, slider="wide")
        for title, index, control, y in (
            ("Q3   At 0%", "Mapping start", start_input, 230),
            ("Q4   At 100%", "Mapping end", handles["Mapping end"], 307),
        ):
            self.add(f"{index} caption", (796, y, 204, 32), handles[index], title, visible=active)
            if driver:
                entry = "Enter range start" if index == "Mapping start" else "Enter range end"
                self.add(f"{index} value", (1000, y, 240, 32), handles[entry], action="Toggle Switch",
                         label_source=handles[index], visible=active, activate_on_focus=True)
            else:
                self.add(f"{index} value", (1000, y, 240, 32), handles[index], visible=active)
            self.add(index, (814, y + 33, PROPERTY_RULER_WIDTH, 37), control, action="Q-Link",
                     visible=active, slider="wide")
        actions = [
            ("Clear", "Clear macro mapping", 796, 407, ((state, 2, 5 if driver else 4),)),
            ("Undo clear", "Undo macro clear", 796, 470 if driver else 407,
             ((handles["Mapping can undo"], 1, 2),)),
            ("Done" if driver else "Apply", "Apply macro mapping", 1021, 407, ()),
            ("Back", "Close macro mapping", 796, 532, ()),
        ]
        if driver:
            actions += [
                ("Clear custom", "Clear macro mapping", 796, 407, ((state, 3, 5),)),
                ("Edit stack", "Edit driver stack", 1021, 532, ((state, 2, 5),)),
                ("Edit custom stack", "Edit driver stack", 1021, 532, ((state, 3, 5),)),
            ]
        for title, handle, x, y, extra in actions:
            self.add(title, (x, y, 219, 55), handles[handle], title.replace(" custom", ""), "Toggle Switch", visible=(*active, *extra))
        self.add("Mapping error", (796, 475, 444, 48), error, "Could not edit mapping",
                 visible=(*active, (error, 1, 2)), size=24.0)

    def branch_undo(self, handles, visible):
        self.add("Undo branch", (530, 555, 198, 43), handles["Undo branch move"], "Undo move",
                 "Toggle Switch", visible=(*visible, (handles["Can undo branch move"], 1, 2)), size=22.0)

    def timeline(self, name, y, count_handle, label_first, slider, cursor, visible, fine_cursor=False,
                 max_count=32, *, group_labels=False):
        ruler = (814, y, PROPERTY_RULER_WIDTH, PROPERTY_RULER_HEIGHT)
        self.add(f"{name} divisions", ruler, count_handle, visible=visible,
            strip=("schema-field-ticks.png", count_handle, 33))
        for count in range(1, max_count + 1):
            cuts = property_cuts(count)
            layout = (*visible, (count_handle, count, 33))
            labels = []
            for index, (left, right) in enumerate(zip(cuts, cuts[1:])):
                width = right - left
                labels.append({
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
                    "bounds": {**self.bounds, "version": 2, "acceptsHWFocus": "No",
                               "bounds": f"{ruler[0] + left + 2} {ruler[1] + 10} {width - 4} 26",
                               "additionalInvalidatingHandles": [
                                   *self.bounds.get("additionalInvalidatingHandles", ()),
                                   *(f"IndexedEnabling/{step}/{steps}/Parameter {handle}"
                                     for handle, step, steps in layout),
                               ]},
                })
            if group_labels:
                # Every label in a layout has the same visibility. Bind it once on
                # the parent so the host doesn't register the same gates per label.
                for label in labels:
                    bounds = label["bounds"]
                    x, top, width, height = map(int, bounds["bounds"].split())
                    bounds.update(version=1, bounds=f"{x - ruler[0]} {top - ruler[1]} {width} {height}")
                    del bounds["additionalInvalidatingHandles"]
                self.add(f"{name} labels {count}", ruler, count_handle, "", visible=layout)
                self.definitions[-1]["value"]["componentsData"] = labels
            else:
                self.controls.extend(labels)
        if slider is None:
            self.add(name, ruler, count_handle, "", visible=visible, cursor=cursor)
        elif fine_cursor:
            self.add(name, ruler, slider, action="Q-Link", visible=visible, cursor=cursor, scrub=True)
        else:
            self.add(name, ruler, slider, action="Q-Link", visible=visible,
                strip=("schema-field-position.png", cursor, 65), scrub=True)


def stack_qlinks(bank):
    first_column = dict(zip((13, 9, 5, 1), bank))
    return {f"Q-Link {knob}": first_column.get(knob, -1) for knob in range(1, 17)}


def macro_tab(tab, folder, definitions, handles):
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

    type_name = controls[0]["componentData"]["type"]
    definition = deepcopy(next(entry for entry in definitions if entry["key"] == type_name))
    definition["key"] = "schemaMacroCard"
    focus = definition["value"]["componentsData"][0]
    focus["bounds"]["bounds"] = f"0 0 {width} {height}"
    definition["value"]["componentsData"] = [
        child("Card", "Image", f"0 0 {width} {height}",
              {"version": 2, "imageType": "Regular", "colour": "0", "image": "schema-macro-card.png"}),
        focus,
        label("Name", 29, "ffe1eae3", "left verticallyCentred", "19 12 138 44"),
        label("Value", 29, "ff72dec2", "right verticallyCentred", "146 12 115 44"),
        child("Value bar", "Slider", "20 66 240 33", {
            "version": 2, "sliderType": "ColourBar", "direction": "Horizontal",
            "backgroundColour": "ff121b17", "outlineColour": "ff526e5d",
            "valueColour": "ff72dec2", "isBipolar": False, "handleName": "Data",
        }),
    ]
    definitions.append(definition)
    summaries = []
    for index, control in enumerate(controls):
        row, col = divmod(index, 4)
        control["componentData"]["type"] = definition["key"]
        control["bounds"]["bounds"] = f"{50 + col * 300} {122 + row * 186} {width} {height}"
        summary = label("Value", 20, "ffa0b2a6", "left verticallyCentred",
                        f"{69 + col * 300} {221 + row * 186} 239 36")
        summary["componentData"]["name"] = f"Macro {index + 1} targets"
        summary["handle remapping"]["map"] = [
            {"key": "Data", "value": f"Parameter {handles[f'Macro targets {index + 1}']}"}
        ]
        summaries.append(summary)
    controls.extend(summaries)
    tab["qlinkBoundsData"] = ["40 112 1200 166", "40 298 1200 166"]
    controls.insert(0, child("Grid", "Image", "0 0 1280 628", {
        "version": 2, "imageType": "Regular", "colour": "0", "image": "schema-macros-grid.png",
    }))
