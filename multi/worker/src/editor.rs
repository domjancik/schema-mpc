use crate::{bridge::Handle, mpc_components, mpc_engine, Result, Session, AUDIO_PEAK, AUDIO_RMS, CLOCK, EXPORT_NAMES, GAIN, HOST_LFO, MACRO, MACRO_NAMES, MIDI_CC, MIDI_GATE, MIDI_INPUT_CC, MIDI_VELOCITY, CC_NAMES, PEAK_EXPORT_NAMES, RMS_EXPORT_NAMES, VELOCITY_NAMES};
use schema_rs::{engine::Command, model::{Bank, FixtureModel, Node}, scenic};
use serde_json::Value;
use std::{collections::BTreeMap, sync::OnceLock};

const STACK_PAGE_ROWS: usize = 5;
const GRID_COLUMNS: usize = 3;
const GRID_ROWS: usize = 3;
const GRID_CELLS: usize = GRID_COLUMNS * GRID_ROWS;
const MAX_VIEW_CELLS: usize = 6 * (7 + 2);
const LIFT_INPUT_EDIT: u32 = 15;

#[derive(Clone, Copy)]
enum GridView {
    Detail,
    Overview,
    Compact,
}

impl GridView {
    fn size(self) -> (usize, usize) {
        match self {
            Self::Detail => (GRID_COLUMNS, GRID_ROWS),
            Self::Overview => (4, 5),
            Self::Compact => (6, 7),
        }
    }

    fn from_level(level: u32) -> Self {
        match level {
            1 => Self::Overview,
            2 => Self::Compact,
            _ => Self::Detail,
        }
    }
}

struct Row<'a> {
    node: &'a Node,
    parent: Option<&'a Node>,
    depth: usize,
}

fn rows<'a>(root: &'a Node, parent: Option<&'a Node>, depth: usize, into: &mut Vec<Row<'a>>) {
    into.push(Row { node: root, parent, depth });
    for child in &root.children {
        rows(child, Some(root), depth + 1, into);
    }
}

fn slot<T>(items: &[T], index: usize) -> Option<&T> {
    items.get(index.min(items.len().saturating_sub(1)))
}

fn display_name(key: &str) -> &str {
    key.rsplit('.').next().unwrap_or(key)
}

fn grid_name(key: &str) -> &str {
    match key {
        "Create.Value.Audio.PeakPower" => "Peak Power",
        AUDIO_PEAK => "Audio Stack Peak",
        AUDIO_RMS => "Audio Stack RMS",
        MIDI_CC => "MIDI CC out",
        MIDI_GATE => "MIDI note gate",
        MIDI_INPUT_CC => "MIDI CC in",
        MIDI_VELOCITY => "MIDI velocity",
        _ => display_name(key),
    }
}
#[derive(Clone)]
pub(crate) struct DriverScope {
    fixture: String,
    trail: Vec<(u64, String)>,
}

fn scoped_root<'a>(mut root: &'a Node, trail: &[(u64, String)]) -> (&'a Node, usize) {
    fn find_in_stack(root: &Node, id: u64) -> Option<&Node> {
        if root.id == id { return Some(root); }
        root.children.iter().find_map(|child| find_in_stack(child, id))
    }
    for (depth, (owner, key)) in trail.iter().enumerate() {
        let Some(driver) = find_in_stack(root, *owner).and_then(|node| node.drivers.get(key))
            else { return (root, depth) };
        root = driver;
    }
    (root, trail.len())
}

fn stack_rows(session: &Session, fixture: usize) -> Vec<Row<'_>> {
    let project = session.document();
    let mut tree = Vec::new();
    if let Some((patch, stack)) = project.fixtures.get(fixture).and_then(|patch| {
        let stack = project.content.get(&patch.id)?.first()?.as_ref()?;
        Some((patch, stack))
    }) {
        let root = session.driver_scope.as_ref().filter(|scope| scope.fixture == patch.id)
            .map_or(&stack.root, |scope| scoped_root(&stack.root, &scope.trail).0);
        rows(root, None, 0, &mut tree);
    }
    tree
}

fn stack_page_row(tree_len: usize, selected: usize, row: usize) -> Option<usize> {
    let selected = selected.min(tree_len.saturating_sub(1));
    let index = selected / STACK_PAGE_ROWS * STACK_PAGE_ROWS + row;
    (row < STACK_PAGE_ROWS && index < tree_len && index < 64).then_some(index)
}

#[derive(Clone, Copy)]
struct GridCard<'a> {
    node: &'a Node,
    block: usize,
    parent: Option<usize>,
    column: usize,
    depth: usize,
    width: usize,
    studs: u16,
    socket: Option<usize>,
    clip: u8,
}

impl GridCard<'_> {
    fn connector(&self, left: usize, columns: usize) -> Option<usize> {
        // Half-column coordinates keep an even-width child's true center.
        (2 * self.column + self.width - 1).checked_sub(2 * left)
            .filter(|offset| *offset < 2 * columns - 1)
    }
}

struct GridLayout<'a> {
    cards: Vec<GridCard<'a>>,
    selection: GridCard<'a>,
    left: usize,
    bottom: usize,
}

fn place_cards<'a>(
    tree: &[Row<'a>], block: usize, parent: Option<usize>, column: usize, fixture: usize,
    folded: &std::collections::BTreeSet<(usize, u64)>, cards: &mut Vec<GridCard<'a>>,
) -> (usize, usize) {
    let row = &tree[block];
    let index = cards.len();
    cards.push(GridCard { node: row.node, block, parent, column, depth: row.depth, width: 1,
        studs: 0, socket: None, clip: 0 });
    let mut next = block + 1;
    let mut width = 0;
    if folded.contains(&(fixture, row.node.id)) {
        while tree.get(next).is_some_and(|child| child.depth > row.depth) { next += 1; }
    } else {
        while tree.get(next).is_some_and(|child| child.depth > row.depth) {
            let (span, end) = place_cards(tree, next, Some(block), column + width, fixture, folded, cards);
            width += span;
            next = end;
        }
    }
    cards[index].width = width.max(1);
    (cards[index].width, next)
}

fn activity_frame(bank: &Bank) -> u8 {
    if let Some(value) = bank.value.filter(|value| value.is_finite()) {
        let level = (16.0 * value.clamp(0.0, 1.0).sqrt()).round() as u8;
        return 1 + if value > 0.0 { level.max(1) } else { 0 };
    }
    if let Some([r, g, b, _]) = bank.colors.as_ref().and_then(|colors| colors.first()).copied() {
        let bits = (u8::from(r >= 0.35) << 2) | (u8::from(g >= 0.35) << 1) | u8::from(b >= 0.35);
        return 18 + bits;
    }
    if let Some(rotation) = bank.rotation {
        let angle = rotation.into_iter().filter(|value| value.is_finite())
            .max_by(|a, b| a.abs().total_cmp(&b.abs())).unwrap_or(0.0);
        return 26 + (12.0 * angle.rem_euclid(1.0)).round() as u8 % 12;
    }
    0
}

struct Property<'a> {
    name: &'a str,
    value: f64,
    min: f64,
    max: f64,
    step: f64,
    options: Option<&'a Vec<Value>>,
    boolean: bool,
    unit: &'static str,
    lfo_shape: bool,
    choices: Option<&'static [&'static str]>,
    color: Option<u32>,
    fixture_reference: Option<&'a str>,
}

impl Property<'_> {
    fn choice_count(&self) -> usize {
        if self.boolean { 2 }
        else if self.lfo_shape { 3 }
        else if let Some(choices) = self.choices { choices.len() }
        else { self.options.map_or(0, Vec::len) }
    }

    fn choice_label(&self, index: usize) -> Option<&str> {
        if self.boolean {
            return ["Off", "On"].get(index).copied();
        }
        if self.lfo_shape {
            return ["Sawtooth", "Triangle", "Sine"].get(index).copied();
        }
        if let Some(choices) = self.choices {
            return choices.get(index).map(|choice| {
                choice.strip_prefix("Export ").and_then(|rest| rest.split_once(' '))
                    .map_or(*choice, |(number, _)| number)
            });
        }
        self.options.and_then(|options| options.get(index)).and_then(Value::as_str)
    }

    fn label(&self) -> String {
        if let Some(color) = self.color {
            return color_text(color);
        }
        self.choice_label(self.value as usize).map(str::to_owned).unwrap_or_else(|| {
            if self.step >= 1. { format!("{:.0}", self.value) } else { format!("{:.2}{}", self.value, self.unit) }
        })
    }
}

fn color_text(color: u32) -> String {
    if color & 255 == 255 {
        format!("#{:06X}", color >> 8)
    } else {
        format!("#{color:08X}")
    }
}

fn properties(node: &Node) -> impl Iterator<Item = Property<'_>> {
    let metadata = scenic::catalog().iter().find(|item| item.key == node.behavior);
    static OFF: Value = Value::Bool(false);
    let legacy_dim_control = (node.behavior == "Create.Color.Color"
        && !node.properties.contains_key("Dim by incoming value"))
        .then_some(("Dim by incoming value", &OFF));
    node.properties.iter().map(|(key, value)| (key.as_str(), value))
        .chain(legacy_dim_control).filter_map(move |(key, current)| {
        let options = metadata.and_then(|item| item.info.get("options")).and_then(|info| info.get(key))
            .and_then(Value::as_array).filter(|options| !options.is_empty());
        let choices: Option<&'static [&'static str]> = match (node.behavior.as_str(), key) {
            (MACRO, "Lane") => Some(&MACRO_NAMES),
            (AUDIO_PEAK, "Export") => Some(&PEAK_EXPORT_NAMES),
            (AUDIO_RMS, "Export") => Some(&RMS_EXPORT_NAMES),
            (MIDI_VELOCITY, "Route") => Some(&VELOCITY_NAMES),
            (MIDI_INPUT_CC, "Route") => Some(&CC_NAMES),
            _ => None,
        };
        let parameter_type = metadata.and_then(|item| item.info.get("parameter_types"))
            .and_then(|types| types.get(key)).and_then(Value::as_str);
        let color = (key == "Color" || parameter_type == Some("Color4"))
            .then(|| scenic::color(current.as_str()?).ok()).flatten()
            .map(|rgba| u32::from_be_bytes(rgba.map(|channel| (channel * 255.).round() as u8)));
        let fixture_reference = (key == "Fixture").then(|| current.as_str()).flatten();
        let value = if color.is_some() || fixture_reference.is_some() {
            0.
        } else if let Some(choices) = choices {
            choices.iter().position(|name| Some(*name) == current.as_str()).unwrap_or(0) as f64
        } else {
            current.as_f64().or_else(|| current.as_bool().map(|v| if v { 1. } else { 0. }))?
        };
        let integer = parameter_type.is_some_and(|kind| kind.starts_with("Int") || kind.starts_with("UInt"));
        let lfo_shape = matches!(node.behavior.as_str(), HOST_LFO | "Create.Value.LFO") && key == "Type";
        let sync = node.behavior == HOST_LFO && node.properties.get("Sync").and_then(Value::as_bool) == Some(true);
        let unit = match key {
            "Beats" => " beats",
            "Period" if node.behavior == HOST_LFO => if sync { " beats" } else { " s" },
            _ => "",
        };
        let (min, max, step): (f64, f64, f64) = if let Some(choices) = choices {
            (0., (choices.len() - 1) as f64, 1.)
        } else if lfo_shape {
            (0., 2., 1.)
        } else if let Some(options) = options {
            (0., options.len().saturating_sub(1).max(1) as f64, 1.)
        } else if current.is_boolean() {
            (0., 1., 1.)
        } else {
            match key {
                "Channel" if matches!(node.behavior.as_str(), MIDI_CC | MIDI_GATE) => (1., 16., 1.),
                "CC" if node.behavior == MIDI_CC => (0., 119., 1.),
                "CC Low" | "CC High" if node.behavior == MIDI_CC => (0., 127., 1.),
                "Smoothing" if node.behavior == MIDI_CC => (0., 500., 1.),
                "Note" if node.behavior == MIDI_GATE => (0., 127., 1.),
                "Velocity" if node.behavior == MIDI_GATE => (1., 127., 1.),
                "Threshold" if node.behavior == MIDI_GATE => (0.01, 1., 0.01),
                "Slot" => (0., (crate::METERS - 1) as f64, 1.),
                "Period" if sync => (0.0625, 32., 0.0625),
                "Beats" => (0.0625, 32., 0.0625),
                "Period" => (0.05, 30., 0.05),
                "Duration" | "Time" | "Interval" | "Attack" | "Decay" | "Filter Time" | "Delay" => (0., 10., 0.01),
                "Minimum" | "Maximum" | "Source Min" | "Source Max" => (-1., 1., 0.01),
                "Gain" if node.behavior == GAIN => (0., 64., 0.01),
                "Gain" | "Scale" => (0., 4., 0.01),
                "X" | "Y" | "Z" => (-10., 10., 0.1),
                "Count" | "Steps" | "Samples" | "Iterations" => (1., 32., 1.),
                _ if integer => (0., 32., 1.),
                _ => (0., 1., 0.01),
            }
        };
        Some(Property {
            name: key, value, min: min.min(value), max: max.max(value), step, options,
            boolean: current.is_boolean(), unit, lfo_shape, choices, color, fixture_reference,
        })
    })
}

fn validate_range(property: &Property<'_>, a: f64, b: f64) -> Result<()> {
    let bounds = property.min - 1e-5..=property.max + 1e-5;
    if property.color.is_some() || property.name == "Seed" || !bounds.contains(&a) || !bounds.contains(&b) {
        return Err("Choose a range within the property bounds".into());
    }
    Ok(())
}

fn source_macro_lane(source: &Node) -> Option<usize> {
    if source.behavior != MACRO || source.bypassed || !source.drivers.is_empty() || !source.children.is_empty() {
        return None;
    }
    let name = source.properties.get("Lane")?.as_str()?;
    MACRO_NAMES.iter().position(|lane| *lane == name)
}

fn parse_macro_driver(driver: &Node) -> Option<(usize, f64, f64)> {
    let [source] = driver.children.as_slice() else { return None };
    if driver.behavior != "Modify.Value.MapTo" || driver.bypassed || !driver.drivers.is_empty()
        || source.behavior != MACRO || source.bypassed || !source.drivers.is_empty() || !source.children.is_empty() {
        return None;
    }
    let name = source.properties.get("Lane")?.as_str()?;
    Some((
        MACRO_NAMES.iter().position(|lane| *lane == name)?,
        driver.properties.get("Minimum")?.as_f64()?,
        driver.properties.get("Maximum")?.as_f64()?,
    ))
}

impl Session {
    fn fixture_choice(&self, reference: &str) -> usize {
        let fixtures = &self.document().fixtures;
        fixtures.iter().position(|fixture| fixture.id == reference)
            .or_else(|| fixtures.iter().position(|fixture| fixture.name == reference))
            .map_or(0, |index| index + 1)
    }

    fn fixture_choice_name(&self, choice: usize) -> Option<&str> {
        if choice == 0 { return Some("None"); }
        self.document().fixtures.get(choice - 1).map(|fixture| fixture.name.as_str())
    }

    fn property_label(&self, property: &Property<'_>) -> String {
        if let Some(reference) = property.fixture_reference {
            let choice = self.fixture_choice(reference);
            if choice == 0 && !reference.is_empty() {
                return format!("Missing: {reference}");
            }
            return self.fixture_choice_name(choice).unwrap_or_default().into();
        }
        property.label()
    }

    fn grid_layout(&self, fixture: usize, selected: usize, view: GridView) -> Option<GridLayout<'_>> {
        let (columns, rows) = view.size();
        let tree = stack_rows(self, fixture);
        tree.first()?;
        let mut cards = Vec::new();
        place_cards(&tree, 0, None, 0, fixture, &self.folded_branches, &mut cards);
        let selected = selected.min(tree.len() - 1);
        let mut ancestor = selected;
        let selection = loop {
            if let Some(card) = cards.iter().find(|card| card.block == ancestor) { break *card; }
            let parent = tree[ancestor].parent?;
            ancestor = tree.iter().position(|row| std::ptr::eq(row.node, parent))?;
        };
        let mut left = selection.column.min(cards[0].width.saturating_sub(columns));
        let mut bottom = selection.depth.saturating_sub(rows - 1);
        if let Some((owner, x, depth)) = self.pocket_cursor {
            if owner == fixture {
                left = left.max(x.saturating_sub(columns - 1)).min(x);
                bottom = bottom.max(depth.saturating_sub(rows - 1)).min(depth);
            }
        }
        Some(GridLayout { cards, selection, left, bottom })
    }

    fn input_marker(&self, fixture: usize, selected: usize, slot: usize, view: GridView) -> usize {
        self.grid_layout(fixture, selected, view)
            .map_or(0, |layout| self.marker_in_layout(fixture, slot, view, &layout, false))
    }

    fn marker_in_layout(&self, fixture: usize, slot: usize, view: GridView, layout: &GridLayout<'_>, lift: bool) -> usize {
        let GridLayout { cards, selection, left, bottom } = layout;
        let (left, bottom) = (*left, *bottom);
        if self.folded_branches.contains(&(fixture, selection.node.id)) { return 0; }
        let (columns, rows) = view.size();
        if !(bottom..bottom + rows).contains(&selection.depth) { return 0; }
        let row = bottom + rows - 1 - selection.depth;
        let gap = if lift {
            let Some(child) = cards.iter().filter(|card| card.parent == Some(selection.block)).nth(slot)
                else { return 0; };
            2 * child.column + child.width
        } else if selection.node.children.is_empty() {
            2 * selection.column + selection.width
        } else {
            2 * cards.iter().filter(|card| card.parent == Some(selection.block)).nth(slot)
                .map_or(selection.column + selection.width, |child| child.column)
        };
        let edge = 2 * columns;
        let position = if gap < 2 * left { edge + 1 }
            else if gap > 2 * left + edge { edge + 2 }
            else { gap - 2 * left };
        1 + row * (edge + 3) + position
    }

    fn grid_neighbor(&self, fixture: usize, selected: usize, edge: usize, view: GridView) -> Option<usize> {
        let layout = self.grid_layout(fixture, selected, view)?;
        Self::neighbor_in_layout(edge, view, &layout)
    }

    fn neighbor_in_layout(edge: usize, view: GridView, layout: &GridLayout<'_>) -> Option<usize> {
        let (columns, rows) = view.size();
        let GridLayout { cards, selection, left, bottom } = layout;
        let (left, bottom) = (*left, *bottom);
        let right = left + columns;
        let top = bottom + rows;
        cards.iter().filter(|card| card.block < 64).filter_map(|card| {
            let end = card.column + card.width;
            let intersects = card.column < right && end > left;
            // First minimize the distance to the edge, then stay in the current lane.
            let cost = match edge {
                0 if end <= left => (left - end, card.depth.abs_diff(selection.depth)),
                1 if card.column >= right => (card.column - right, card.depth.abs_diff(selection.depth)),
                2 if card.depth >= top && intersects => (card.depth - top, card.column.abs_diff(selection.column)),
                3 if card.depth < bottom && intersects => (bottom - card.depth, card.column.abs_diff(selection.column)),
                _ => return None,
            };
            Some((cost, card.block))
        }).min().map(|(_, block)| block)
    }

    fn grid(&self, fixture: usize, selected: usize) -> [Option<GridCard<'_>>; GRID_CELLS] {
        let view = self.grid_view(fixture, selected, GridView::Detail, false);
        std::array::from_fn(|cell| view[cell])
    }

    fn grid_view(&self, fixture: usize, selected: usize, view: GridView, previews: bool)
        -> [Option<GridCard<'_>>; MAX_VIEW_CELLS]
    {
        self.grid_layout(fixture, selected, view).map_or([None; MAX_VIEW_CELLS],
            |layout| Self::project_layout(&layout, view, previews))
    }

    fn project_layout<'a>(layout: &GridLayout<'a>, view: GridView, previews: bool)
        -> [Option<GridCard<'a>>; MAX_VIEW_CELLS]
    {
        let mut viewport: [Option<GridCard<'_>>; MAX_VIEW_CELLS] = [None; MAX_VIEW_CELLS];
        let GridLayout { cards, left, bottom, .. } = layout;
        let (left, bottom) = (*left, *bottom);
        let (columns, rows) = view.size();
        let top = bottom + rows - 1 + usize::from(previews);
        let right = left + columns;
        let last_row = rows - 1 + 2 * usize::from(previews);
        let mut slots: [Option<usize>; 64] = [None; 64];
        for mut card in cards.iter().copied() {
            if card.block >= slots.len() { continue; }
            let end = card.column + card.width;
            if card.column >= right || end <= left {
                continue;
            }
            if let Some(socket) = card.connector(left, columns) {
                if let Some(parent) = card.parent.and_then(|parent| slots[parent])
                    .and_then(|slot| viewport[slot].as_mut())
                {
                    let offset = socket - 2 * (parent.column.max(left) - left);
                    parent.studs |= 1 << offset;
                }
                card.socket = Some(socket - 2 * (card.column.max(left) - left));
            }
            let Some(row) = top.checked_sub(card.depth).filter(|row| *row <= last_row) else {
                continue;
            };
            let start = card.column.max(left);
            card.clip = u8::from(card.column < left) | (u8::from(end > right) << 1);
            card.width = end.min(right) - start;
            let slot = row * columns + start - left;
            slots[card.block] = Some(slot);
            viewport[slot] = Some(card);
        }
        viewport
    }

    fn grid_feedback(&self, fixture: usize, selected: usize, view: GridView) -> [u8; MAX_VIEW_CELLS] {
        let snapshot = self.engine.snapshot();
        let Some(frame) = snapshot.fixtures.get(fixture) else { return [0; MAX_VIEW_CELLS] };
        self.grid_view(fixture, selected, view, false).map(|card| {
            card.and_then(|card| frame.nodes.get(&format!("0/{}", card.node.id)))
                .map_or(0, activity_frame)
        })
    }

    pub(crate) fn apply_native(&mut self, command: Command) -> Result<()> {
        let next = self.revision().checked_add(1).ok_or("Revision limit")?;
        self.engine.apply(command)?;
        self.revision = next;
        let project = self.engine.project();
        self.folded_branches.retain(|&(fixture, node)| {
            project.fixtures.get(fixture).and_then(|patch| project.content.get(&patch.id))
                .and_then(|layers| layers.first()).and_then(Option::as_ref)
                .and_then(|stack| stack.root.find(node)).is_some_and(|node| !node.children.is_empty())
        });
        Ok(())
    }

    fn set_fixture_patch(&mut self, index: usize, address: u16, model: u16, pixels: usize) -> Result<()> {
        let mut fixture = self.document().fixtures.get(index).ok_or("Choose a fixture")?.clone();
        if model < 3 {
            fixture.model = [FixtureModel::Dimmer, FixtureModel::Rgb, FixtureModel::Rgbw][model as usize];
            fixture.dmx_model = None;
        } else {
            fixture.dmx_model = Some(self.document().dmx_models.keys().nth(usize::from(model) - 3)
                .ok_or("Choose an available model")?.clone());
        }
        if !(1..=512).contains(&pixels) { return Err("Invalid pixel count".into()); }
        fixture.address = address;
        fixture.pixel_positions.truncate(pixels);
        while fixture.pixel_positions.len() < pixels {
            let [x, y, z] = fixture.pixel_positions.last().copied().unwrap_or([0.; 3]);
            fixture.pixel_positions.push([x + 1., y, z]);
        }
        self.apply_native(Command::SetFixture { fixture })
    }

    fn move_branch(&mut self, fixture: usize, source: u64, target: usize, revision: u64) -> Result<usize> {
        let gap = slot(&stack_rows(self, fixture), target).ok_or("Choose a destination")?.node.children.len();
        self.move_branch_to_gap(fixture, source, target, gap, revision)
    }

    fn move_branch_to_gap(&mut self, fixture: usize, source: u64, target: usize, gap: usize, revision: u64) -> Result<usize> {
        if self.revision() != revision {
            return Err("The stack changed. Mark the branch again.".into());
        }
        let fixture_id = self.document().fixtures.get(fixture).ok_or("Choose a fixture")?.id.clone();
        let tree = stack_rows(self, fixture);
        let target = tree.get(target).ok_or("Choose a destination")?.node;
        let source_row = tree.iter().find(|row| row.node.id == source).ok_or("Source branch is missing")?;
        let parent = source_row.parent.ok_or("The root cannot move")?;
        if source_row.node.find(target.id).is_some() || gap > target.children.len() {
            return Err("Invalid branch destination".into());
        }
        let parent_id = parent.id;
        let target_id = target.id;
        let old = parent.children.iter().position(|node| node.id == source).ok_or("Source input is missing")?;
        let adjusted = gap - usize::from(parent_id == target_id && old < gap);
        if adjusted == old && parent_id == target_id {
            return Ok(tree.iter().position(|row| row.node.id == source).unwrap_or(0));
        }
        let previous = self.document().content[&fixture_id][0].clone().ok_or("Stack is missing")?;
        let mut stack = previous.clone();
        let moving = stack.root.find_mut(parent_id).ok_or("Source parent is missing")?.children.remove(old);
        stack.root.find_mut(target_id).ok_or("Destination is missing")?.children.insert(adjusted, moving);
        self.apply_native(Command::ReplaceLayer { fixture: fixture_id, layer: 0, stack: Some(stack) })?;
        self.branch_undo = Some((fixture, source, self.revision(), previous));
        Ok(stack_rows(self, fixture).iter().position(|row| row.node.id == source).unwrap_or(0))
    }

    fn undo_branch(&mut self, fixture: usize) -> Result<usize> {
        let Some((index, source, revision, previous)) = self.branch_undo.as_ref() else {
            return Err("No branch move to undo".into());
        };
        if *index != fixture || *revision != self.revision() {
            return Err("Stack changed since the move".into());
        }
        let fixture_id = self.document().fixtures[fixture].id.clone();
        let (source, stack) = (*source, previous.clone());
        self.apply_native(Command::ReplaceLayer { fixture: fixture_id, layer: 0, stack: Some(stack) })?;
        self.branch_undo = None;
        Ok(stack_rows(self, fixture).iter().position(|row| row.node.id == source).unwrap_or(0))
    }

    fn driver_target(&self, fixture: usize, block: usize, field: usize) -> Result<(&str, &Node, Property<'_>)> {
        let fixture_id = self.document().fixtures.get(fixture).ok_or("Choose a fixture")?.id.as_str();
        if block == usize::MAX {
            let scope = self.driver_scope.as_ref().filter(|scope| scope.fixture == fixture_id)
                .ok_or("Choose a driver scope")?;
            let (owner, key) = scope.trail.last().ok_or("Choose a driver scope")?;
            let node = self.document().content.get(fixture_id).and_then(|layers| layers.first())
                .and_then(Option::as_ref).and_then(|stack| stack.root.find(*owner)).ok_or("Driver owner is missing")?;
            let property = properties(node).find(|property| property.name == key).ok_or("Driver property is missing")?;
            return Ok((fixture_id, node, property));
        }
        let tree = stack_rows(self, fixture);
        let node = tree.get(block).ok_or("Choose a block")?.node;
        let property = properties(node).nth(field).ok_or("Choose a property")?;
        Ok((fixture_id, node, property))
    }

    fn enter_driver(&mut self, fixture: usize, block: usize, field: usize) -> Result<()> {
        if block == usize::MAX { return Err("Choose a property on the stack".into()); }
        let (fixture_id, node, property) = self.driver_target(fixture, block, field)?;
        if !node.drivers.contains_key(property.name) { return Err("Choose a driver".into()); }
        let (fixture_id, owner, key) = (fixture_id.to_owned(), node.id, property.name.to_owned());
        let scope = self.driver_scope.get_or_insert_with(|| DriverScope { fixture: fixture_id.clone(), trail: vec![] });
        if scope.fixture != fixture_id {
            *scope = DriverScope { fixture: fixture_id, trail: vec![] };
        }
        scope.trail.push((owner, key));
        self.pocket_cursor = None;
        self.marked_branch = None;
        Ok(())
    }

    fn leave_driver(&mut self, fixture: usize) -> Option<(usize, usize)> {
        let patch = self.document().fixtures.get(fixture)?.id.clone();
        let scope = self.driver_scope.as_mut().filter(|scope| scope.fixture == patch)?;
        let (owner, key) = scope.trail.pop()?;
        if scope.trail.is_empty() { self.driver_scope = None; }
        self.pocket_cursor = None;
        self.marked_branch = None;
        let tree = stack_rows(self, fixture);
        let block = tree.iter().position(|row| row.node.id == owner).unwrap_or(0);
        let field = tree.get(block).and_then(|row| properties(row.node).position(|prop| prop.name == key)).unwrap_or(0);
        Some((block, field))
    }

    fn repair_driver_scope(&mut self, fixture: usize) -> Option<(usize, usize)> {
        let patch = self.document().fixtures.get(fixture)?.id.clone();
        let scope = self.driver_scope.as_ref()?;
        if scope.fixture != patch {
            self.driver_scope = None;
            return Some((0, 0));
        }
        let depth = self.document().content.get(&patch).and_then(|layers| layers.first())
            .and_then(Option::as_ref).map_or(0, |stack| scoped_root(&stack.root, &scope.trail).1);
        if depth == scope.trail.len() { return None; }
        self.driver_scope.as_mut()?.trail.truncate(depth + 1);
        self.leave_driver(fixture)
    }

    fn driver_breadcrumb(&self, fixture: usize) -> String {
        let Some(patch) = self.document().fixtures.get(fixture) else { return String::new() };
        let Some(scope) = self.driver_scope.as_ref().filter(|scope| scope.fixture == patch.id) else { return String::new() };
        let Some(stack) = self.document().content.get(&patch.id).and_then(|layers| layers.first())
            .and_then(Option::as_ref) else { return String::new() };
        scope.trail.iter().fold(patch.name.clone(), |mut title, (owner, key)| {
            if let Some(node) = stack.root.find(*owner) {
                title.push_str(&format!(" › {} › ∿ {key}", grid_name(&node.behavior)));
            }
            title
        })
    }

    fn macro_driver(&self, fixture: usize, block: usize, field: usize) -> [f32; 6] {
        let Ok((_, node, property)) = self.driver_target(fixture, block, field) else { return [0.; 6] };
        let driven = node.drivers.get(property.name);
        let start = property.min as f32;
        let end = property.max as f32;
        let eligible = property.color.is_none() && property.name != "Seed" && start < end
            && node.properties.get(property.name).is_some_and(|value| value.is_number() || value.is_boolean());
        if !eligible {
            return [if driven.is_some() { 4. } else { 0. }, 0., start, end, start, end];
        }
        let range = node.driver_ranges.get(property.name).copied();
        match driven {
            None => [1., 0., property.min.max(0.).min(property.max) as f32,
                property.max.min(1.).max(property.min) as f32, start, end],
            Some(driver) => {
                let legacy = parse_macro_driver(driver);
                let lane = source_macro_lane(driver).or_else(|| legacy.filter(|_| range.is_none()).map(|(lane, _, _)| lane));
                let [a, b] = range.or_else(|| legacy.map(|(_, a, b)| [a, b]))
                    .unwrap_or([property.min.max(0.).min(property.max), property.max.min(1.).max(property.min)]);
                [if lane.is_some() { 2. } else { 3. }, lane.unwrap_or(0) as f32, a as f32, b as f32, start, end]
            }
        }
    }

    fn set_macro_driver(&mut self, fixture: usize, block: usize, field: usize, lane: usize, a: f64, b: f64) -> Result<()> {
        let (fixture_id, node, property) = self.driver_target(fixture, block, field)?;
        validate_range(&property, a, b)?;
        let name = *MACRO_NAMES.get(lane).ok_or("Choose a macro")?;
        let key = property.name.to_owned();
        let node_id = node.id;
        let fixture = fixture_id.to_owned();
        let range = [a, b];
        let driver = node.drivers.get(&key);
        let mut commands = Vec::new();
        if let Some(source) = driver.filter(|source| source_macro_lane(source).is_some()) {
            if source_macro_lane(source) != Some(lane) {
                commands.push(Command::SetProperty { fixture: fixture.clone(), layer: 0, node: source.id,
                    key: "Lane".into(), value: name.into() });
            }
        } else {
            if driver.is_some_and(|driver| parse_macro_driver(driver).is_none() || node.driver_ranges.contains_key(&key)) {
                return Err("Choose the range editor for this driver".into());
            }
            let source = Node {
                id: 0, behavior: MACRO.into(), bypassed: false, drivers: BTreeMap::new(), children: vec![],
                driver_ranges: BTreeMap::new(), properties: BTreeMap::from([("Lane".into(), name.into())]),
            };
            commands.push(Command::SetDriver { fixture: fixture.clone(), layer: 0, node: node_id,
                key: key.clone(), driver: Some(source) });
        }
        commands.push(Command::SetDriverRange { fixture, layer: 0, node: node_id, key, range });
        self.apply_native(Command::Batch { commands })
    }

    fn set_driver_range(&mut self, fixture: usize, block: usize, field: usize, a: f64, b: f64) -> Result<()> {
        let (fixture_id, node, property) = self.driver_target(fixture, block, field)?;
        validate_range(&property, a, b)?;
        if !node.driver_ranges.contains_key(property.name) {
            if let Some((lane, _, _)) = node.drivers.get(property.name).and_then(parse_macro_driver) {
                return self.set_macro_driver(fixture, block, field, lane, a, b);
            }
        }
        self.apply_native(Command::SetDriverRange { fixture: fixture_id.into(), layer: 0, node: node.id,
            key: property.name.into(), range: [a, b] })
    }

    fn attach_driver(&mut self, fixture: usize, block: usize, field: usize, candidate: usize, tap: Option<usize>) -> Result<()> {
        let (id, node, property) = self.driver_target(fixture, block, field)?;
        let mut source = if let Some(tap) = tap {
            if !(1..=crate::METERS).contains(&tap) { return Err("Choose a Tap".into()); }
            let tree = scenic::parse(&format!(
                "name: Audio driver\nstack:\n  Modify.Value.AttackDecay:\n    Attack: 0.02\n    Decay: 0.25\n    in:\n      - Create.Value.Audio.PeakPower: {{Slot: {tap}}}\n"
            ))?;
            tree.root
        } else {
            let behavior = catalog_key(candidate).ok_or("Choose a block")?;
            scenic::with_plugins(mpc_components()?, || scenic::new_node(behavior, 0))?
        };
        source.bypassed = false;
        let start = property.min.max(if tap.is_some() && property.name == "Amount" { 0.15 } else { 0. }).min(property.max);
        let end = property.max.min(1.).max(property.min);
        validate_range(&property, start, end)?;
        let mut commands = vec![Command::SetDriver { fixture: id.into(), layer: 0, node: node.id,
            key: property.name.into(), driver: Some(source) }];
        if !node.driver_ranges.contains_key(property.name) {
            commands.push(Command::SetDriverRange { fixture: id.into(), layer: 0, node: node.id,
                key: property.name.into(), range: [start, end] });
        }
        self.apply_native(Command::Batch { commands })
    }

    fn clear_macro_driver(&mut self, fixture: usize, block: usize, field: usize) -> Result<()> {
        let (fixture, node, property) = self.driver_target(fixture, block, field)?;
        if !node.drivers.contains_key(property.name) { return Err("No driver is assigned".into()); }
        let value = self.engine.driven_property(fixture, 0, node.id, property.name)
            .cloned().unwrap_or_else(|| node.properties[property.name].clone());
        self.apply_native(Command::Batch { commands: vec![
            Command::SetDriver { fixture: fixture.into(), layer: 0, node: node.id, key: property.name.into(), driver: None },
            Command::SetProperty { fixture: fixture.into(), layer: 0, node: node.id, key: property.name.into(), value },
        ]})?;
        self.macro_clear_undo = Some((self.revision(), Command::Undo));
        Ok(())
    }

    fn undo_macro_clear(&mut self) -> Result<()> {
        let (revision, command) = self.macro_clear_undo.take().ok_or("No macro clear to undo")?;
        if revision != self.revision() { return Err("The graph changed after clearing the macro".into()); }
        self.apply_native(command)
    }

    fn edit_grid_property(&mut self, fixture: usize, block: usize, field: usize, position: f64, absolute: bool) -> Result<()> {
        if !position.is_finite() { return Err("Invalid property position".into()); }
        let fixture_id = self.document().fixtures.get(fixture).ok_or("Choose a fixture")?.id.clone();
        let tree = stack_rows(self, fixture);
        let node = slot(&tree, block).ok_or("Choose a block")?.node;
        let property = properties(node).nth(field).ok_or("Choose a property")?;
        if node.drivers.contains_key(property.name) { return Err("This property is driven".into()); }
        if property.color.is_some() { return Err("Use the color editor".into()); }
        let (min, max) = if property.fixture_reference.is_some() {
            (0., self.document().fixtures.len() as f64)
        } else { (property.min, property.max) };
        let number = if absolute {
            let raw = position;
            if raw < min || raw > max { return Err("Value is outside this property's range".into()); }
            if property.fixture_reference.is_some() || property.step >= 1. { raw.round() } else { raw }
        } else if property.fixture_reference.is_some() {
            (position.clamp(0., 1.) * max).round()
        } else {
            let raw = property.min + position.clamp(0., 1.) * (property.max - property.min);
            ((raw / property.step).round() * property.step).clamp(property.min, property.max)
        };
        let value = if property.fixture_reference.is_some() {
            let choice = number as usize;
            Value::String(if choice == 0 { String::new() }
                else { self.document().fixtures[choice - 1].id.clone() })
        } else if let Some(choices) = property.choices {
            serde_json::json!(choices[number as usize])
        } else if property.boolean {
            Value::Bool(number >= 0.5)
        } else if property.step >= 1. {
            serde_json::json!(number as i64)
        } else {
            serde_json::json!(number)
        };
        if node.properties.get(property.name) == Some(&value) { return Ok(()); }
        self.apply_native(Command::SetProperty {
            fixture: fixture_id, layer: 0, node: node.id, key: property.name.into(), value,
        })
    }

    fn grid_color(&self, fixture: usize, block: usize, field: usize) -> Option<u32> {
        let tree = stack_rows(self, fixture);
        properties(tree.get(block)?.node).nth(field)?.color
    }

    fn edit_grid_color(&mut self, fixture: usize, block: usize, field: usize, color: u32, revision: u64) -> Result<()> {
        if self.revision() != revision { return Err("The stack changed while editing the color".into()); }
        let fixture_id = self.document().fixtures.get(fixture).ok_or("Choose a fixture")?.id.clone();
        let tree = stack_rows(self, fixture);
        let node = tree.get(block).ok_or("Choose a block")?.node;
        let property = properties(node).nth(field).ok_or("Choose a property")?;
        if node.drivers.contains_key(property.name) { return Err("This property is driven".into()); }
        let before = property.color.ok_or("Choose a color property")?;
        if before == color { return Ok(()); }
        self.apply_native(Command::SetProperty {
            fixture: fixture_id, layer: 0, node: node.id, key: property.name.into(), value: Value::String(color_text(color)),
        })
    }

    fn local_edit(&mut self, fixture: usize, block: usize, field: usize,
                  candidate: usize, action: u32, value: f32, address: u16) -> Result<usize> {
        let project = self.document();
        let fixture = project.fixtures.get(fixture).ok_or("Choose an existing fixture")?;
        let fixture_id = fixture.id.clone();
        if action == 6 {
            let mut draft = mpc_engine(project.clone())?;
            let mut fixture = fixture.clone();
            fixture.address = address;
            draft.apply(Command::SetFixture { fixture })?;
            self.replace(self.revision(), draft.project().clone())?;
            return Ok(block);
        }
        let behavior = || {
            if action == 7 {
                return Ok("Modify.Value.Clamp".to_owned());
            }
            catalog_key(candidate).map(str::to_owned)
                .ok_or_else(|| "Choose a block type".to_owned())
        };
        let stack = project.content.get(&fixture_id).and_then(|layers| layers.first())
            .and_then(Option::as_ref);
        let Some(stack) = stack else {
            if !matches!(action, 1 | 7 | 11) {
                return Err("Use Add to start the stack".into());
            }
            let key = behavior()?;
            let stack = scenic::with_plugins(mpc_components()?, || {
                scenic::parse(&format!("name: Stack\nstack:\n  {key}: {{}}\n"))
            })?;
            let mut draft = mpc_engine(project.clone())?;
            draft.apply(Command::ReplaceLayer { fixture: fixture_id, layer: 0, stack: Some(stack) })?;
            self.replace(self.revision(), draft.project().clone())?;
            return Ok(0);
        };
        let tree = stack_rows(self, self.document().fixtures.iter().position(|patch| patch.id == fixture_id).unwrap());
        let row = slot(&tree, block).ok_or("Choose a block")?;
        let block = block.min(tree.len() - 1);
        let mut node = row.node.id;
        if action == 12 {
            let key = behavior()?;
            let mut stack = stack.clone();
            let target = stack.root.find_mut(node).ok_or("Choose a block")?;
            if key == target.behavior { return Ok(block); }
            let mut replacement = scenic::with_plugins(mpc_components()?, || scenic::new_node(&key, node))?;
            for (name, value) in &mut replacement.properties {
                if let Some(previous) = target.properties.get(name).filter(|v| {
                    v.is_number() && value.is_number() || std::mem::discriminant(*v) == std::mem::discriminant(value)
                }) {
                    *value = previous.clone();
                    if let Some(driver) = target.drivers.get(name) {
                        replacement.drivers.insert(name.clone(), driver.clone());
                        if let Some(range) = target.driver_ranges.get(name) {
                            replacement.driver_ranges.insert(name.clone(), *range);
                        }
                    }
                }
            }
            replacement.children = std::mem::take(&mut target.children);
            replacement.bypassed = target.bypassed;
            *target = replacement;
            self.apply_native(Command::ReplaceLayer { fixture: fixture_id, layer: 0, stack: Some(stack) })?;
            return Ok(block);
        }
        if matches!(action, 4 | 5) {
            let parent = row.parent.ok_or("The root has no siblings")?;
            let index = parent.children.iter().position(|sibling| sibling.id == node)
                .ok_or("Choose a sibling")?;
            let other = if action == 5 { index.checked_add(1) } else { index.checked_sub(1) }
                .filter(|index| *index < parent.children.len())
                .ok_or("There is no sibling in that direction")?;
            let mut draft = project.clone();
            let root = &mut draft.content.get_mut(&fixture_id).unwrap()[0].as_mut().unwrap().root;
            root.find_mut(parent.id).unwrap().children.swap(index, other);
            let stack = draft.content.get_mut(&fixture_id).unwrap()[0].take();
            let fixture_index = self.document().fixtures.iter().position(|patch| patch.id == fixture_id).unwrap();
            self.apply_native(Command::ReplaceLayer { fixture: fixture_id, layer: 0, stack })?;
            let selection = stack_rows(self, fixture_index).iter().position(|row| row.node.id == node).unwrap_or(0);
            return Ok(selection);
        }
        if action == 3 && block == 0 {
            let scope = self.driver_scope.as_ref().filter(|scope| scope.fixture == fixture_id)
                .and_then(|scope| scope.trail.last());
            if let Some((owner, key)) = scope {
                let [child] = row.node.children.as_slice() else {
                    return Err("Use Clear driver for this driver root".into());
                };
                let mut stack = stack.clone();
                stack.root.find_mut(*owner).ok_or("Driver owner is missing")?
                    .drivers.insert(key.clone(), child.clone());
                self.apply_native(Command::ReplaceLayer { fixture: fixture_id, layer: 0, stack: Some(stack) })?;
                return Ok(0);
            }
        }
        let input_index = match action {
            11 => field.min(row.node.children.len()),
            LIFT_INPUT_EDIT => {
                node = row.node.children.get(field).ok_or("Choose an existing input")?.id;
                field
            }
            13 | 14 => {
                let parent = row.parent.ok_or("The root has no siblings")?;
                let index = parent.children.iter().position(|candidate| candidate.id == node)
                    .ok_or("Choose a sibling")?;
                node = parent.id;
                index + usize::from(action == 14)
            }
            _ => row.node.children.len(),
        };
        let command = match action {
            0 => {
                if !value.is_finite() {
                    return Err("Invalid property value".into());
                }
                let (key, old) = row.node.properties.iter().nth(field).ok_or("Choose a property")?;
                let value = match old {
                    Value::Bool(_) => Value::Bool(value >= 0.5),
                    Value::Number(_) => serde_json::json!(value),
                    _ => return Err("Open Studio to edit this property type".into()),
                };
                Command::SetProperty { fixture: fixture_id.clone(), layer: 0, node, key: key.clone(), value }
            }
            1 | 11 | 13 | 14 => Command::AddInput { index: Some(input_index), fixture: fixture_id.clone(), layer: 0, node, behavior: behavior()? },
            2 | 7 | LIFT_INPUT_EDIT => Command::WrapNode { fixture: fixture_id.clone(), layer: 0, node, behavior: behavior()? },
            3 => Command::DeleteNode { fixture: fixture_id.clone(), layer: 0, node, branch: false },
            8 | 9 if row.node.behavior == "Modify.Value.Clamp" && value.is_finite() => {
                let key = if action == 8 { "Minimum" } else { "Maximum" };
                Command::SetProperty { fixture: fixture_id.clone(), layer: 0, node,
                    key: key.into(), value: serde_json::json!(value.clamp(0.0, 1.0)) }
            }
            10 => Command::SetNodeBypassed { fixture: fixture_id.clone(), layer: 0, node, bypassed: value >= 0.5 },
            _ => return Err("Choose an edit".into()),
        };
        let fixture_index = self.document().fixtures.iter().position(|patch| patch.id == fixture_id).unwrap();
        self.apply_native(command)?;
        let edited = stack_rows(self, fixture_index);
        let selection = if matches!(action, 1 | 11 | 13 | 14) {
            edited.iter().position(|entry| {
                entry.parent.is_some_and(|parent| parent.id == node &&
                    parent.children.get(input_index).is_some_and(|child| entry.node.id == child.id))
            }).unwrap_or(block)
        } else if action == LIFT_INPUT_EDIT {
            edited.iter().position(|entry| entry.node.children.iter().any(|input| input.id == node))
                .unwrap_or(block)
        } else {
            block.min(edited.len().saturating_sub(1))
        };
        Ok(selection)
    }

    fn label(&self, kind: u32, fixture: usize, block: usize, field: usize, candidate: usize) -> String {
        if kind == 27 {
            let mut first = None;
            let mut count = 0;
            for patch in &self.document().fixtures {
                for stack in self.document().content.get(&patch.id).into_iter().flatten().flatten() {
                    let mut tree = Vec::new();
                    rows(&stack.root, None, 0, &mut tree);
                    for row in tree {
                        for (name, driver) in &row.node.drivers {
                            if source_macro_lane(driver).or_else(|| parse_macro_driver(driver).map(|m| m.0)) == Some(candidate) {
                                count += 1;
                                if first.is_none() { first = Some(format!("{} {}", grid_name(&row.node.behavior), name)); }
                            }
                        }
                    }
                }
            }
            return match (first, count) {
                (None, _) => "No assignments".into(),
                (Some(first), 1) => first,
                (Some(first), _) => format!("{first} +{}", count - 1),
            };
        }
        if matches!(kind, 24 | 28) {
            let view = if kind == 28 { GridView::Compact } else { GridView::Overview };
            return self.grid_view(fixture, block, view, false).get(candidate).copied().flatten()
                .map_or_else(String::new, |card| grid_name(&card.node.behavior).to_owned());
        }
        if (32..32 + GRID_CELLS as u32).contains(&kind) {
            return self.grid(fixture, block)[(kind - 32) as usize]
                .map_or_else(String::new, |card| grid_name(&card.node.behavior).to_owned());
        }
        if (48..48 + GRID_CELLS as u32).contains(&kind) {
            return self.grid(fixture, block)[(kind - 48) as usize]
                .and_then(|card| properties(card.node).nth(candidate))
                .map_or_else(String::new, |property| format!("{} {}", property.name, self.property_label(&property)));
        }
        if kind == 18 {
            return catalog_title(candidate).to_owned();
        }
        if kind == 22 {
            return match catalog_key(candidate) {
                Some(GAIN) => "Modify / Value".into(),
                Some(CLOCK | HOST_LFO) => "Create / Value / MPC Clock".into(),
                Some(MACRO) => "Create / Value / MPC Automation".into(),
                Some(key) => key.rsplit_once('.').map_or(String::new(), |(path, _)| path.replace('.', " / ")),
                None => String::new(),
            };
        }
        if kind == 2 {
            return scenic::catalog().get(candidate).map_or("Choose type", |item| display_name(item.key)).to_owned();
        }
        let Some(patch) = self.document().fixtures.get(fixture) else { return "No fixture".into() };
        if kind == 3 {
            return format!("DMX {}", patch.address);
        }
        let tree = stack_rows(self, fixture);
        if (6..11).contains(&kind) {
            return stack_page_row(tree.len(), block, (kind - 6) as usize)
                .map_or_else(String::new, |index| {
                    let row = &tree[index];
                    let mark = if index == block.min(tree.len() - 1) { ">" } else { "·" };
                    let indent = "  ".repeat(row.depth.min(5));
                    format!("{mark} {indent}{}", display_name(&row.node.behavior))
                });
        }
        if tree.is_empty() {
            return "Empty stack".into();
        }
        let block = block.min(tree.len() - 1);
        let block = match kind {
            4 if block > 0 => block - 1,
            5 if block + 1 < tree.len() => block + 1,
            4 | 5 => return "—".into(),
            _ => block,
        };
        let row = &tree[block];
        if kind == 17 {
            return grid_name(&row.node.behavior).to_owned();
        }
        if kind == 23 {
            return properties(row.node).nth(field)
                .and_then(|property| {
                    if property.fixture_reference.is_some() { self.fixture_choice_name(candidate) }
                    else { property.choice_label(candidate) }.map(str::to_owned)
                }).unwrap_or_default();
        }
        if kind == 19 || kind == 20 {
            return properties(row.node).nth(field).map_or_else(
                || if kind == 19 { "No editable property".into() } else { String::new() },
                |mut property| {
                    if kind == 19 { return property.name.into(); }
                    if let Some(value) = self.engine.driven_property(&patch.id, 0, row.node.id, property.name) {
                        property.value = value.as_f64().or_else(|| value.as_bool().map(|v| f64::from(u8::from(v))))
                            .unwrap_or(property.value);
                    }
                    if property.name == "Export" && matches!(row.node.behavior.as_str(), AUDIO_PEAK | AUDIO_RMS) {
                        let slot = property.value as usize;
                        let live = self.audio_exports.is_some_and(|exports| exports[slot][0] >= 0.);
                        return format!("{} · {}", EXPORT_NAMES[slot], if live { "Live" } else { "Missing" });
                    }
                    self.property_label(&property)
                },
            );
        }
        if kind == 21 {
            return if field >= row.node.children.len() { "After inputs".into() } else { format!("Before input {}", field + 1) };
        }
        if kind == 1 {
            return row.node.properties.iter().nth(field)
                .map_or_else(|| "No property".into(), |(key, value)| format!("{key} {}", value));
        }
        let indentation = ".".repeat(row.depth.min(5));
        format!("{} {}{}", block + 1, indentation, display_name(&row.node.behavior))
    }
}

#[no_mangle]
pub unsafe extern "C" fn schema_session_edit(
    handle: *const Handle, fixture: usize, block: usize, field: usize,
    candidate: usize, action: u32, value: f32, address: u16,
) -> i32 {
    let Some(handle) = handle.as_ref() else { return -1 };
    handle.shared.with_session(|session| session.local_edit(fixture, block, field, candidate, action, value, address))
        .map_or(-1, |selection| selection as i32)
}

#[no_mangle]
pub unsafe extern "C" fn schema_session_editor_label(
    handle: *const Handle, kind: u32, fixture: usize, block: usize, field: usize,
    candidate: usize, destination: *mut u8, capacity: usize,
) -> bool {
    let Some(handle) = handle.as_ref() else { return false };
    if destination.is_null() || capacity < 2 {
        return false;
    }
    let label = handle.shared.with_session(|session| session.label(kind, fixture, block, field, candidate));
    let mut length = label.len().min(capacity - 1);
    while !label.is_char_boundary(length) {
        length -= 1;
    }
    std::ptr::copy_nonoverlapping(label.as_ptr(), destination, length);
    *destination.add(length) = 0;
    true
}

#[no_mangle]
pub unsafe extern "C" fn schema_session_set_fixture_patch(
    handle: *const Handle, index: usize, address: u16, model: u16, pixels: usize, revision: u64,
) -> i32 {
    let Some(handle) = handle.as_ref() else { return -1 };
    match handle.shared.with_session(|session| {
        if session.revision() != revision { return Err("Patch changed".into()); }
        session.set_fixture_patch(index, address, model, pixels)
    }) {
        Ok(()) => 1,
        Err(reason) if reason == "Patch changed" => -6,
        Err(reason) if reason.starts_with("Channel collision") => -2,
        Err(reason) if reason.starts_with("Invalid channel range") => -3,
        Err(reason) if reason.starts_with("Choose an available model") => -4,
        Err(_) => -1,
    }
}

#[no_mangle]
pub extern "C" fn schema_session_catalog_size() -> usize {
    scenic::catalog().len() + MPC_TYPES.len()
}

const MPC_TYPES: [&str; 10] = [GAIN, CLOCK, HOST_LFO, MACRO, AUDIO_PEAK, AUDIO_RMS, MIDI_CC, MIDI_GATE, MIDI_VELOCITY, MIDI_INPUT_CC];

fn catalog_key(index: usize) -> Option<&'static str> {
    let catalog = scenic::catalog();
    if index < catalog.len() { Some(catalog[index].key) }
    else { MPC_TYPES.get(index - catalog.len()).copied() }
}

#[cfg(test)]
fn catalog_index(key: &str) -> Option<usize> {
    (0..schema_session_catalog_size()).find(|&index| catalog_key(index) == Some(key))
}

fn catalog_title(index: usize) -> &'static str {
    scenic::catalog().get(index).map_or_else(
        || catalog_key(index).map_or("", grid_name), catalog_name
    )
}

fn catalog_family(key: &str) -> usize {
    if matches!(key, GAIN | MIDI_CC | MIDI_GATE) { return 1; }
    if matches!(key, CLOCK | HOST_LFO | MACRO | AUDIO_PEAK | AUDIO_RMS | MIDI_VELOCITY | MIDI_INPUT_CC) { return 0; }
    match key.split('.').next() {
        Some("Create") => 0,
        Some("Modify") => 1,
        Some("Combine") => 2,
        _ => 3,
    }
}

fn catalog_name(item: &scenic::Behavior) -> &str {
    match item.key {
        "Create.Value.Audio.PeakPower" => "Peak Power",
        "Create.Value.LFO" => "Oscillator (LFO)",
        _ => item.info.get("name").and_then(Value::as_str).unwrap_or_else(|| grid_name(item.key)),
    }
}

struct CatalogFamily {
    all: Vec<usize>,
    subcategories: Vec<(&'static str, Vec<usize>)>,
}

fn catalog_domain(index: usize) -> &'static str {
    let key = catalog_key(index).unwrap_or_default();
    match key {
        CLOCK => "Timing",
        MACRO => "Automation",
        AUDIO_PEAK | AUDIO_RMS => "Audio",
        MIDI_CC | MIDI_GATE | MIDI_VELOCITY | MIDI_INPUT_CC => "MIDI",
        GAIN | HOST_LFO => "Value",
        _ if key.split('.').any(|part| part == "Audio") => "Audio",
        _ => scenic::catalog().get(index)
            .and_then(|item| item.info.get("domain"))
            .and_then(Value::as_str)
            .unwrap_or("Utility"),
    }
}

fn picker_catalog() -> &'static [CatalogFamily; 4] {
    static CATALOG: OnceLock<[CatalogFamily; 4]> = OnceLock::new();
    CATALOG.get_or_init(|| {
        let favorites = ["Create.Value.Constant", "Create.Value.Audio.PeakPower", HOST_LFO, CLOCK, MACRO,
                         "Modify.Value.Clamp", GAIN, "Combine.Add", "Combine.Multiply"];
        let mut families: [Vec<usize>; 4] = std::array::from_fn(|_| Vec::new());
        for (index, key) in (0..schema_session_catalog_size()).filter_map(|index| catalog_key(index).map(|key| (index, key))) {
            families[catalog_family(key)].push(index);
        }
        families.map(|mut all| {
            all.sort_by_key(|&index| {
                let key = catalog_key(index).unwrap_or_default();
                (favorites.iter().position(|&favorite| key == favorite).unwrap_or(favorites.len()),
                 key.rsplit_once('.').map_or("", |(path, _)| path), catalog_title(index))
            });
            let mut domains: BTreeMap<_, Vec<_>> = BTreeMap::new();
            for &index in &all {
                domains.entry(catalog_domain(index)).or_default().push(index);
            }
            CatalogFamily { all, subcategories: domains.into_iter().collect() }
        })
    })
}

fn catalog_items(family: usize, subcategory: usize) -> &'static [usize] {
    let Some(family) = picker_catalog().get(family) else { return &[] };
    if subcategory == 0 {
        &family.all
    } else {
        family.subcategories.get(subcategory - 1).map_or(&[], |(_, indices)| indices.as_slice())
    }
}

fn subcategory_count(family: usize) -> usize {
    picker_catalog().get(family).map_or(0, |family| family.subcategories.len() + 1)
}

fn subcategory_label(family: usize, subcategory: usize) -> Option<&'static str> {
    let family = picker_catalog().get(family)?;
    if subcategory == 0 {
        Some("All")
    } else {
        family.subcategories.get(subcategory - 1).map(|(label, _)| *label)
    }
}

#[no_mangle]
pub extern "C" fn schema_session_grid_catalog(family: usize, subcategory: usize, position: usize) -> usize {
    catalog_items(family, subcategory).get(position).copied().unwrap_or(usize::MAX)
}

#[no_mangle]
pub extern "C" fn schema_session_grid_subcategory_count(family: usize) -> usize {
    subcategory_count(family)
}

#[no_mangle]
pub unsafe extern "C" fn schema_session_grid_subcategory_label(
    family: usize, subcategory: usize, length: *mut usize,
) -> *const u8 {
    let Some(length) = length.as_mut() else { return std::ptr::null() };
    let label = subcategory_label(family, subcategory).unwrap_or("");
    *length = label.len();
    label.as_ptr()
}

#[no_mangle]
pub unsafe extern "C" fn schema_session_grid_neighbor(
    handle: *const Handle, fixture: usize, selected: usize, edge: usize, level: u32,
) -> i32 {
    let Some(handle) = handle.as_ref() else { return -1 };
    handle.shared.with_session(|session| session.grid_neighbor(fixture, selected, edge, GridView::from_level(level)))
        .map_or(-1, |block| block as i32)
}

#[no_mangle]
pub unsafe extern "C" fn schema_session_stack_row(
    handle: *const Handle, fixture: usize, selected: usize, row: usize,
) -> i32 {
    let Some(handle) = handle.as_ref() else { return -1 };
    handle.shared.with_session(|session| {
        stack_page_row(stack_rows(session, fixture).len(), selected, row)
            .map_or(-1, |index| index as i32)
    })
}

#[no_mangle]
pub unsafe extern "C" fn schema_session_grid_fold(
    handle: *const Handle, fixture: usize, block: usize, toggle: bool,
) -> u32 {
    let Some(handle) = handle.as_ref() else { return 0 };
    handle.shared.with_session(|session| {
        let tree = stack_rows(session, fixture);
        let Some(row) = tree.get(block).filter(|row| !row.node.children.is_empty()) else { return 0 };
        let key = (fixture, row.node.id);
        let folded = session.folded_branches.contains(&key);
        if toggle {
            if folded { session.folded_branches.remove(&key); }
            else { session.folded_branches.insert(key); }
        }
        if folded != toggle { 2 } else { 1 }
    })
}

#[no_mangle]
pub unsafe extern "C" fn schema_session_pocket_nudge(
    handle: *const Handle, fixture: usize, block: usize, field: usize, increase: bool, fine: bool,
) -> bool {
    handle.as_ref().is_some_and(|handle| handle.shared.with_session(|session| {
        let rows = stack_rows(session, fixture);
        let Some(node) = slot(&rows, block).map(|row| row.node) else { return false; };
        let Some(property) = properties(node).nth(field) else { return false; };
        if let Some(reference) = property.fixture_reference {
            let current = session.fixture_choice(reference);
            let next = if increase { (current + 1).min(session.document().fixtures.len()) }
                else { current.saturating_sub(1) };
            return session.edit_grid_property(fixture, block, field, next as f64, true).is_ok();
        }
        let step = if property.step < 1. {
            (property.max - property.min) * if fine { 0.01 } else { 0.05 }
        } else {
            property.step
        };
        let value = property.value + if increase { step } else { -step };
        session.edit_grid_property(fixture, block, field, value.clamp(property.min, property.max), true).is_ok()
    }))
}

#[no_mangle]
pub unsafe extern "C" fn schema_session_pocket_cursor(
    handle: *const Handle, fixture: usize, selected: usize, level: u32, action: i32,
    destination: *mut [usize; 4],
) {
    let (Some(handle), Some(result)) = (handle.as_ref(), destination.as_mut()) else { return };
    *result = [usize::MAX, 0, 0, usize::MAX];
    handle.shared.with_session(|session| {
        if action == -2 {
            session.pocket_cursor = None;
            return;
        }
        let view = GridView::from_level(level);
        let Some(layout) = session.grid_layout(fixture, selected, view) else { return };
        let selection = layout.selection;
        let maximum_x = layout.cards[0].width - 1;
        let maximum_depth = layout.cards.iter().map(|card| card.depth).max().unwrap_or(0);
        let (mut column, mut depth) = session.pocket_cursor
            .filter(|(owner, _, _)| *owner == fixture && action != -1)
            .map(|(_, column, depth)| (column, depth))
            .unwrap_or((selection.column, selection.depth));
        match action {
            0 => column = column.saturating_sub(1),
            1 => column += 1,
            2 => depth += 1,
            3 => depth = depth.saturating_sub(1),
            _ => {}
        }
        column = column.min(maximum_x);
        depth = depth.min(maximum_depth);
        let target = layout.cards.iter().find(|card| card.depth == depth &&
            (card.column..card.column + card.width).contains(&column));
        if let Some(target) = target.filter(|card| card.block < 64) {
            result[0] = target.block;
            result[1] = target.node.children.len();
            if let Some((index, child)) = layout.cards.iter().filter(|card| card.parent == Some(target.block))
                .enumerate().find(|(_, child)| (child.column..child.column + child.width).contains(&column)) {
                result[1] = index;
                result[3] = child.block;
            }
        }
        session.pocket_cursor = Some((fixture, column, depth));
        let selected = if result[0] == usize::MAX { selected } else { result[0] };
        if let Some(layout) = session.grid_layout(fixture, selected, view) {
            let (columns, rows) = view.size();
            result[2] = 1 + (layout.bottom + rows - 1 - depth) * columns + column - layout.left;
        }
    });
}

#[no_mangle]
pub unsafe extern "C" fn schema_session_pocket_blocks(
    handle: *const Handle, fixture: usize, selected: usize, destination: *mut [u32; 64],
) -> usize {
    let (Some(handle), Some(destination)) = (handle.as_ref(), destination.as_mut()) else { return 0 };
    handle.shared.with_session(|session| {
        let Some(layout) = session.grid_layout(fixture, selected, GridView::Detail) else { return 0 };
        let mut count = 0;
        for card in layout.cards.iter().filter(|card| card.block < 64) {
            destination[count] = card.block as u32;
            count += 1;
        }
        count
    })
}

#[no_mangle]
pub unsafe extern "C" fn schema_session_grid_step(
    handle: *const Handle, fixture: usize, selected: usize, step: i32,
) -> usize {
    let Some(handle) = handle.as_ref() else { return selected };
    handle.shared.with_session(|session| {
        let Some(layout) = session.grid_layout(fixture, selected, GridView::Detail) else { return 0; };
        let visible: Vec<_> = layout.cards.iter().filter(|card| card.block < 64).collect();
        let at = visible.iter().position(|card| card.block == layout.selection.block).unwrap_or(0);
        visible[(at as i32 + step).clamp(0, visible.len() as i32 - 1) as usize].block
    })
}

const VIEW_LABEL_BYTES: usize = 48;
const CARD_VALUE_ROWS: usize = 3;

#[repr(C)]
pub struct StackViewSnapshot {
    cards: [i32; MAX_VIEW_CELLS],
    edges: [i32; 4],
    marker: i32,
    labels: [[u8; VIEW_LABEL_BYTES]; MAX_VIEW_CELLS],
    values: [[u8; VIEW_LABEL_BYTES]; GRID_CELLS * CARD_VALUE_ROWS],
}

fn copy_view_label(label: &str, destination: &mut [u8]) {
    let mut length = label.len().min(destination.len() - 1);
    while !label.is_char_boundary(length) { length -= 1; }
    destination[..length].copy_from_slice(&label.as_bytes()[..length]);
}

fn card_value_labels(session: &Session, node: &Node, values: &mut [[u8; VIEW_LABEL_BYTES]]) {
    for (property, value) in properties(node).zip(values) {
        copy_view_label(&format!("{} {}", property.name, session.property_label(&property)), value);
    }
}

#[no_mangle]
pub unsafe extern "C" fn schema_session_card_values(
    handle: *const Handle, fixture: usize, block: usize,
    destination: *mut [[u8; VIEW_LABEL_BYTES]; CARD_VALUE_ROWS],
) {
    let (Some(handle), Some(out)) = (handle.as_ref(), destination.as_mut()) else { return };
    *out = [[0; VIEW_LABEL_BYTES]; CARD_VALUE_ROWS];
    handle.shared.with_session(|session| {
        let tree = stack_rows(session, fixture);
        if let Some(row) = tree.get(block) {
            card_value_labels(session, row.node, out);
        }
    });
}

fn pack_view_card(card: Option<GridCard<'_>>, selected: usize) -> i32 {
    let Some(card) = card else { return -1 };
    let body = catalog_family(&card.node.behavior) * 2 + usize::from(card.block == selected);
    // Non-overlapping child spans never put two studs on adjacent half-columns.
    let studs = (0..card.studs).filter(|mask| mask & (mask >> 1) == 0).count();
    let socket = card.socket.map_or(0, |offset| offset + 1);
    (card.block | (card.width << 6) | (body << 9) | (studs << 12) | (socket << 20) |
        (usize::from(card.clip) << 24)) as i32
}

#[no_mangle]
pub unsafe extern "C" fn schema_session_stack_view(
    handle: *const Handle, fixture: usize, selected: usize, level: u32, input: usize,
    destination: *mut StackViewSnapshot,
) {
    let (Some(handle), Some(out)) = (handle.as_ref(), destination.as_mut()) else { return };
    *out = StackViewSnapshot {
        cards: [-1; MAX_VIEW_CELLS], edges: [-1; 4], marker: 0,
        labels: [[0; VIEW_LABEL_BYTES]; MAX_VIEW_CELLS],
        values: [[0; VIEW_LABEL_BYTES]; GRID_CELLS * CARD_VALUE_ROWS],
    };
    handle.shared.with_session(|session| {
        let view = GridView::from_level(level);
        let Some(layout) = session.grid_layout(fixture, selected, view) else { return };
        out.marker = session.marker_in_layout(fixture, input, view, &layout, false) as i32;
        out.edges = std::array::from_fn(|edge|
            Session::neighbor_in_layout(edge, view, &layout).map_or(-1, |block| block as i32));
        let (columns, rows) = view.size();
        for (index, card) in Session::project_layout(&layout, view, true).into_iter().enumerate() {
            out.cards[index] = pack_view_card(card, selected);
            let (Some(card), Some(cell)) = (card, index.checked_sub(columns)) else { continue };
            if cell >= columns * rows { continue; }
            copy_view_label(grid_name(&card.node.behavior), &mut out.labels[cell]);
            if level == 0 {
                let first = cell * CARD_VALUE_ROWS;
                card_value_labels(session, card.node, &mut out.values[first..first + CARD_VALUE_ROWS]);
            }
        }
    });
}

#[no_mangle]
pub unsafe extern "C" fn schema_session_grid_view(
    handle: *const Handle, fixture: usize, selected: usize, level: u32, destination: *mut [i32; MAX_VIEW_CELLS],
) {
    let (Some(handle), Some(destination)) = (handle.as_ref(), destination.as_mut()) else { return };
    *destination = handle.shared.with_session(|session| {
        session.grid_view(fixture, selected, GridView::from_level(level), true)
            .map(|card| pack_view_card(card, selected))
    });
}

#[no_mangle]
pub unsafe extern "C" fn schema_session_grid_input_marker(
    handle: *const Handle, fixture: usize, selected: usize, slot: usize, level: u32,
) -> usize {
    handle.as_ref().map_or(0, |handle| handle.shared.with_session(|session| {
        session.input_marker(fixture, selected, slot, GridView::from_level(level))
    }))
}

#[no_mangle]
pub unsafe extern "C" fn schema_session_grid_lift_marker(
    handle: *const Handle, fixture: usize, selected: usize, slot: usize, level: u32,
) -> usize {
    handle.as_ref().map_or(0, |handle| handle.shared.with_session(|session| {
        let view = GridView::from_level(level);
        session.grid_layout(fixture, selected, view)
            .map_or(0, |layout| session.marker_in_layout(fixture, slot, view, &layout, true))
    }))
}

#[no_mangle]
pub unsafe extern "C" fn schema_session_grid_feedback(
    handle: *const Handle, fixture: usize, selected: usize, level: u32, frames: *mut [u8; MAX_VIEW_CELLS],
) {
    let (Some(handle), Some(frames)) = (handle.as_ref(), frames.as_mut()) else { return };
    *frames = handle.shared.with_session(|session| session.grid_feedback(fixture, selected, GridView::from_level(level)));
}

#[derive(serde::Serialize, serde::Deserialize)]
pub(crate) struct PocketTarget {
    fixture: String,
    node: u64,
    behavior: String,
    property: String,
    endpoint: Option<usize>,
}

impl Session {
    fn bind_pocket(&mut self, pad: usize, fixture: usize, block: usize, field: usize) -> Result<()> {
        if pad >= self.pocket.len() { return Err("Unknown pad".into()); }
        let id = &self.document().fixtures.get(fixture).ok_or("Choose a fixture")?.id;
        let tree = stack_rows(self, fixture);
        let node = tree.get(block).ok_or("Choose a block")?.node;
        let property = properties(node).nth(field).ok_or("Choose a property")?;
        if property.color.is_some() || property.fixture_reference.is_some()
            || node.drivers.contains_key(property.name) || property.max <= property.min {
            return Err("Choose a free numeric, switch or menu property".into());
        }
        self.pocket[pad] = Some(PocketTarget {
            fixture: id.clone(), node: node.id, behavior: node.behavior.clone(), property: property.name.into(), endpoint: None,
        });
        Ok(())
    }

    fn bind_pocket_endpoint(&mut self, pad: usize, fixture: usize, block: usize, field: usize, endpoint: usize) -> Result<()> {
        if pad >= self.pocket.len() || endpoint > 1 { return Err("Unknown pad or endpoint".into()); }
        let (id, owner, property) = self.driver_target(fixture, block, field)?;
        if !owner.driver_ranges.contains_key(property.name) {
            return Err("Set the output range before mapping it".into());
        }
        self.pocket[pad] = Some(PocketTarget {
            fixture: id.into(), node: owner.id, behavior: owner.behavior.clone(),
            property: property.name.into(), endpoint: Some(endpoint),
        });
        Ok(())
    }

    fn pocket_endpoint(&self, pad: usize) -> Option<(usize, &PocketTarget, Property<'_>, [f64; 2])> {
        let target = self.pocket.get(pad)?.as_ref()?;
        target.endpoint?;
        let fixture = self.document().fixtures.iter().position(|item| item.id == target.fixture)?;
        let owner = self.document().content.get(&target.fixture)?.first()?.as_ref()?.root.find(target.node)?;
        if target.behavior != owner.behavior { return None; }
        let property = properties(owner).find(|property| property.name == target.property && property.max > property.min)?;
        let range = *owner.driver_ranges.get(&target.property)?;
        Some((fixture, target, property, range))
    }

    fn resolve_pocket(&self, pad: usize) -> Option<(usize, usize, usize, f32)> {
        if let Some((fixture, target, property, range)) = self.pocket_endpoint(pad) {
            let endpoint = target.endpoint?;
            let position = (range[endpoint] - property.min) / (property.max - property.min);
            return Some((fixture, usize::MAX, endpoint, position.clamp(0., 1.) as f32));
        }
        let target = self.pocket.get(pad)?.as_ref()?;
        if target.endpoint.is_some() { return None; }
        let fixture = self.document().fixtures.iter().position(|item| item.id == target.fixture)?;
        let tree = stack_rows(self, fixture);
        let block = tree.iter().position(|row| row.node.id == target.node && row.node.behavior == target.behavior)?;
        let node = tree[block].node;
        let (field, property) = properties(node).enumerate().find(|(_, property)| property.name == target.property)?;
        if node.drivers.contains_key(property.name) || property.color.is_some()
            || property.fixture_reference.is_some() || property.max <= property.min {
            return None;
        }
        Some((fixture, block, field, ((property.value - property.min) / (property.max - property.min)) as f32))
    }

    fn move_pocket(&mut self, pad: usize, position: &mut f32, value: i32, relative: bool) -> Result<()> {
        let (fixture, block, field, _) = self.resolve_pocket(pad).ok_or("The pad target is unavailable")?;
        if relative && value == 0 { return Ok(()); }
        let next = if relative {
            (*position + value as f32 / 8192. * 0.016).clamp(0., 1.)
        } else {
            value as f32 / 127.
        };
        if block == usize::MAX {
            let (_, target, property, mut range) = self.pocket_endpoint(pad).ok_or("Output range is unavailable")?;
            let value = property.min + f64::from(next) * (property.max - property.min);
            let previous = range[field];
            range[field] = if property.step >= 1. { value.round() } else { value };
            if previous != range[field] {
                self.apply_native(Command::SetDriverRange { fixture: target.fixture.clone(), layer: 0,
                    node: target.node, key: target.property.clone(), range })?;
            }
        } else {
            self.edit_grid_property(fixture, block, field, f64::from(next), false)?;
        }
        *position = next;
        Ok(())
    }

    #[cfg(test)]
    fn pocket_position(&self, pad: usize) -> Option<f32> {
        self.resolve_pocket(pad).map(|(_, _, _, position)| position)
    }
}

#[no_mangle]
pub unsafe extern "C" fn schema_session_pocket_bind(
    handle: *const Handle, pad: usize, fixture: usize, block: usize, field: usize,
) -> bool {
    handle.as_ref().is_some_and(|handle| handle.shared.with_session(|session| {
        session.bind_pocket(pad, fixture, block, field).is_ok()
    }))
}

#[no_mangle]
pub unsafe extern "C" fn schema_session_pocket_bind_endpoint(
    handle: *const Handle, pad: usize, fixture: usize, block: usize, field: usize, endpoint: usize,
) -> bool {
    handle.as_ref().is_some_and(|handle| handle.shared.with_session(|session| {
        session.bind_pocket_endpoint(pad, fixture, block, field, endpoint).is_ok()
    }))
}

#[no_mangle]
pub unsafe extern "C" fn schema_session_pocket_target(
    handle: *const Handle, pad: usize, selection: *mut [usize; 3], position: *mut f32,
) -> bool {
    let (Some(handle), Some(selection), Some(position)) = (handle.as_ref(), selection.as_mut(), position.as_mut())
        else { return false };
    handle.shared.with_session(|session| {
        let Some((fixture, block, field, value)) = session.resolve_pocket(pad) else { return false };
        *selection = [fixture, block, field];
        *position = value;
        true
    })
}

#[no_mangle]
pub unsafe extern "C" fn schema_session_pocket_move(
    handle: *const Handle, pad: usize, position: *mut f32, value: i32, relative: bool,
) -> bool {
    let (Some(handle), Some(position)) = (handle.as_ref(), position.as_mut()) else { return false };
    handle.shared.with_session(|session| session.move_pocket(pad, position, value, relative).is_ok())
}

#[no_mangle]
pub unsafe extern "C" fn schema_session_grid_field(
    handle: *const Handle, fixture: usize, block: usize, field: usize, result: *mut [f32; 6],
) {
    let (Some(handle), Some(result)) = (handle.as_ref(), result.as_mut()) else { return };
    *result = handle.shared.with_session(|session| {
        let tree = stack_rows(session, fixture);
        let Some(row) = slot(&tree, block) else { return [0.; 6] };
        let count = properties(row.node).count();
        let property = properties(row.node).nth(field.min(count.saturating_sub(1)));
        if let Some(reference) = property.as_ref().and_then(|property| property.fixture_reference) {
            let count_fixtures = session.document().fixtures.len();
            let choice = session.fixture_choice(reference) as f32;
            return [count as f32, choice / count_fixtures.max(1) as f32,
                row.node.children.len() as f32, choice, 3., (count_fixtures + 1) as f32];
        }
        let (position, actual, kind, choices) = property.map_or((0., 0., 0., 0.), |prop| (
            ((prop.value - prop.min) / (prop.max - prop.min)) as f32, prop.value as f32,
            if prop.color.is_some() { 6. } else if prop.boolean { 2. } else if prop.lfo_shape { 4. } else if prop.choice_count() != 0 { 3. } else if prop.step >= 1. { 5. } else { 1. },
            prop.choice_count() as f32,
        ));
        [count as f32, position, row.node.children.len() as f32, actual, kind, choices]
    });
}

#[no_mangle]
pub unsafe extern "C" fn schema_session_driver_command(
    handle: *const Handle, fixture: usize, block: usize, field: usize, action: u32,
    choice: usize, revision: u64, selected: *mut [usize; 2],
) -> bool {
    let Some(handle) = handle.as_ref() else { return false };
    handle.shared.with_session(|session| {
        let selection = match action {
            0 => session.enter_driver(fixture, block, field).ok().map(|_| (0, 0)),
            1 => session.leave_driver(fixture),
            2 | 3 if session.revision() == revision => {
                let (candidate, tap) = if action == 3 { (0, Some(choice)) } else { (choice, None) };
                session.attach_driver(fixture, block, field, candidate, tap).ok()
                    .and_then(|_| session.enter_driver(fixture, block, field).ok()).map(|_| (0, 0))
            }
            4 => session.repair_driver_scope(fixture),
            _ => None,
        };
        if let Some((block, field)) = selection {
            if let Some(selected) = selected.as_mut() { *selected = [block, field]; }
            true
        } else { false }
    })
}

#[no_mangle]
pub unsafe extern "C" fn schema_session_driver_label(
    handle: *const Handle, fixture: usize, block: usize, field: usize, kind: u32,
    label: *mut u8, capacity: usize,
) -> bool {
    let Some(handle) = handle.as_ref() else { return false };
    if label.is_null() || capacity == 0 { return false; }
    handle.shared.with_session(|session| {
        let text = if kind == 0 {
            session.driver_breadcrumb(fixture)
        } else if let Ok((id, node, mut property)) = session.driver_target(fixture, block, field) {
            if kind == 1 {
                let range = session.macro_driver(fixture, block, field);
                if range[0] < 2. { return false; }
                property.value = f64::from(range[2]);
                let start = property.label();
                property.value = f64::from(range[3]);
                format!("Range {start} → {}", property.label())
            } else if kind == 2 {
                format!("{} › {}", grid_name(&node.behavior), property.name)
            } else {
                session.engine.driven_property(id, 0, node.id, property.name).map_or_else(
                    || "Waiting for signal".into(), |value| {
                        property.value = value.as_f64().or_else(|| value.as_bool().map(|on| f64::from(u8::from(on))))
                            .unwrap_or(property.value);
                        format!("{} · {}", property.name, property.label())
                    })
            }
        } else { String::new() };
        let mut count = text.len().min(capacity - 1);
        while !text.is_char_boundary(count) { count -= 1; }
        std::ptr::copy_nonoverlapping(text.as_ptr(), label, count);
        *label.add(count) = 0;
        !text.is_empty()
    })
}

#[no_mangle]
pub unsafe extern "C" fn schema_session_driver_signal(
    handle: *const Handle, fixture: usize, block: usize, field: usize,
) -> f32 {
    let Some(handle) = handle.as_ref() else { return 0. };
    handle.shared.with_session(|session| {
        let Ok((id, owner, property)) = session.driver_target(fixture, block, field) else { return 0. };
        let Some(root) = owner.drivers.get(property.name) else { return 0. };
        session.engine.current_node_value(id, 0, root.id).unwrap_or(0.).clamp(0., 1.) as f32
    })
}

#[no_mangle]
pub unsafe extern "C" fn schema_session_grid_macro(
    handle: *const Handle, fixture: usize, block: usize, field: usize, result: *mut [f32; 7], revision: *mut u64,
) {
    let (Some(handle), Some(result)) = (handle.as_ref(), result.as_mut()) else { return };
    handle.shared.with_session(|session| {
        result[..6].copy_from_slice(&session.macro_driver(fixture, block, field));
        result[6] = f32::from(session.macro_clear_undo.as_ref()
            .is_some_and(|(revision, _)| *revision == session.revision()));
        if let Some(revision) = revision.as_mut() { *revision = session.revision(); }
    });
}

#[no_mangle]
pub unsafe extern "C" fn schema_session_grid_edit_macro(
    handle: *const Handle, fixture: usize, block: usize, field: usize, action: usize, lane: usize, a: f32, b: f32,
    revision: u64,
) -> bool {
    handle.as_ref().is_some_and(|handle| handle.shared.with_session(|session| match action {
        0 | 1 | 3 if session.revision() != revision => false,
        0 => session.set_macro_driver(fixture, block, field, lane, a.into(), b.into()).is_ok(),
        1 => session.clear_macro_driver(fixture, block, field).is_ok(),
        2 => session.undo_macro_clear().is_ok(),
        3 => session.set_driver_range(fixture, block, field, a.into(), b.into()).is_ok(),
        _ => false,
    }))
}

#[no_mangle]
pub unsafe extern "C" fn schema_session_grid_set_field(
    handle: *const Handle, fixture: usize, block: usize, field: usize, position: f32, absolute: bool,
) -> bool {
    handle.as_ref().is_some_and(|handle| handle.shared.with_session(|session| {
        session.edit_grid_property(fixture, block, field, f64::from(position), absolute).is_ok()
    }))
}

#[no_mangle]
pub unsafe extern "C" fn schema_session_grid_color(
    handle: *const Handle, fixture: usize, block: usize, field: usize, color: *mut u32, revision: *mut u64,
) -> bool {
    let (Some(handle), Some(color), Some(revision)) = (handle.as_ref(), color.as_mut(), revision.as_mut()) else {
        return false;
    };
    handle.shared.with_session(|session| {
        let Some(value) = session.grid_color(fixture, block, field) else { return false };
        *color = value;
        *revision = session.revision();
        true
    })
}

#[no_mangle]
pub unsafe extern "C" fn schema_session_grid_set_color(
    handle: *const Handle, fixture: usize, block: usize, field: usize, color: u32, revision: u64,
) -> bool {
    handle.as_ref().is_some_and(|handle| handle.shared.with_session(|session| {
        session.edit_grid_color(fixture, block, field, color, revision).is_ok()
    }))
}

#[no_mangle]
pub unsafe extern "C" fn schema_session_grid_branch(
    handle: *const Handle, fixture: usize, block: usize, action: u32, gap: usize,
) -> i32 {
    let Some(handle) = handle.as_ref() else { return -1 };
    handle.shared.with_session(|session| {
        if action == 0 {
            session.marked_branch = None;
            return 0;
        }
        if action == 1 {
            let tree = stack_rows(session, fixture);
            let Some(row) = slot(&tree, block).filter(|row| row.parent.is_some()) else { return -1 };
            let source = row.node.id;
            session.marked_branch = Some((fixture, source, session.revision()));
            return 0;
        }
        if action == 3 {
            return session.undo_branch(fixture).map(|selection| selection as i32).unwrap_or(-1);
        }
        if action == 4 {
            return i32::from(session.branch_undo.as_ref().is_some_and(|(index, _, revision, _)|
                *index == fixture && *revision == session.revision()));
        }
        let Some((marked_fixture, source, revision)) = session.marked_branch else { return -1 };
        if marked_fixture != fixture { return -1; }
        if revision != session.revision() {
            session.marked_branch = None;
            return -2;
        }
        let folded = stack_rows(session, fixture).get(block)
            .is_some_and(|row| session.folded_branches.contains(&(fixture, row.node.id)));
        let moved = if folded { session.move_branch(fixture, source, block, revision) }
            else { session.move_branch_to_gap(fixture, source, block, gap, revision) };
        match moved {
            Ok(selection) => {
                session.marked_branch = None;
                selection as i32
            }
            Err(_) => -1,
        }
    })
}

#[no_mangle]
pub unsafe extern "C" fn schema_session_grid_properties(
    handle: *const Handle, fixture: usize, selected: usize, values: *mut f32,
) -> bool {
    let Some(handle) = handle.as_ref() else { return false };
    handle.shared.with_session(|session| {
        let rows = stack_rows(session, fixture);
        let Some(row) = slot(&rows, selected) else { return false };
        let number = |name, default| row.node.properties.get(name).and_then(Value::as_f64).unwrap_or(default) as f32;
        *values = number("Minimum", 0.0);
        *values.add(1) = number("Maximum", 1.0);
        *values.add(2) = if row.node.bypassed { 1.0 } else { 0.0 };
        row.node.behavior == "Modify.Value.Clamp"
    })
}

#[no_mangle]
pub unsafe extern "C" fn schema_session_step(
    handle: *const Handle, fixture: usize, block: usize, step: i32,
) -> usize {
    let Some(handle) = handle.as_ref() else { return block };
    handle.shared.with_session(|session| {
        let last = stack_rows(session, fixture).len().saturating_sub(1);
        block.min(last).saturating_add_signed(step as isize).min(last)
    })
}

#[no_mangle]
pub extern "C" fn schema_session_candidate(category: u32, position: f32) -> usize {
    let candidates = || scenic::catalog().iter().enumerate().filter(|(_, item)| match category {
        1 => item.key.contains(".Audio."),
        2 => item.key.starts_with("Modify.Value."),
        3 => item.key.starts_with("Combine."),
        4 => item.key.starts_with("Create.Value.") && !item.key.contains(".Audio."),
        _ => true,
    });
    let last = candidates().count().saturating_sub(1);
    let selected = (position.clamp(0.0, 1.0) * last as f32).round() as usize;
    candidates().nth(selected).map_or(usize::MAX, |(index, _)| index)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn pocket_numeric_steps_scale_with_the_property_range() {
        use crate::bridge::{schema_session_create, schema_session_destroy};
        unsafe {
            let graph = schema_session_create();
            (*graph).shared.with_session(|session| {
                let mut project = session.document().clone();
                let fixture = project.fixtures[0].id.clone();
                project.content.get_mut(&fixture).unwrap()[0] = Some(scenic::parse(
                    "name: Pad steps\nstack:\n  Modify.Value.Clamp:\n    Minimum: -0.5\n    in:\n      - Create.Value.Constant: {Value: 0.25}\n",
                ).unwrap());
                session.replace(0, project).unwrap();
            });
            let minimum = (*graph).shared.with_session(|session| {
                properties(stack_rows(session, 0)[0].node).position(|property| property.name == "Minimum").unwrap()
            });
            assert!(schema_session_pocket_nudge(graph, 0, 0, minimum, true, false));
            assert!(schema_session_pocket_nudge(graph, 0, 1, 0, true, false));
            (*graph).shared.with_session(|session| {
                let rows = stack_rows(session, 0);
                assert!((properties(rows[0].node).nth(minimum).unwrap().value + 0.4).abs() < 1e-6);
                assert!((properties(rows[1].node).next().unwrap().value - 0.30).abs() < 1e-6);
            });
            assert!(schema_session_pocket_nudge(graph, 0, 0, minimum, false, true));
            assert!(schema_session_pocket_nudge(graph, 0, 1, 0, false, true));
            (*graph).shared.with_session(|session| {
                let rows = stack_rows(session, 0);
                assert!((properties(rows[0].node).nth(minimum).unwrap().value + 0.42).abs() < 1e-6);
                assert!((properties(rows[1].node).next().unwrap().value - 0.29).abs() < 1e-6);
            });
            schema_session_destroy(graph);
        }
    }

    #[test]
    fn pocket_steps_clamp_at_bounds_and_keep_discrete_choices() {
        use crate::bridge::{schema_session_create, schema_session_destroy};
        unsafe {
            let graph = schema_session_create();
            (*graph).shared.with_session(|session| {
                let mut project = session.document().clone();
                let fixture = project.fixtures[0].id.clone();
                project.content.get_mut(&fixture).unwrap()[0] = Some(scenic::parse(
                    "name: Pad bounds\nstack:\n  Create.Value.LFO: {Period: 0.06, Type: 1}\n",
                ).unwrap());
                session.replace(0, project).unwrap();
            });
            let (period, shape) = (*graph).shared.with_session(|session| {
                let rows = stack_rows(session, 0);
                let index = |name| properties(rows[0].node).position(|property| property.name == name).unwrap();
                (index("Period"), index("Type"))
            });
            assert!(schema_session_pocket_nudge(graph, 0, 0, period, false, true));
            assert!(schema_session_pocket_nudge(graph, 0, 0, shape, false, true));
            assert!(schema_session_pocket_nudge(graph, 0, 0, shape, false, false));
            (*graph).shared.with_session(|session| {
                let rows = stack_rows(session, 0);
                assert_eq!(properties(rows[0].node).nth(period).unwrap().value, 0.05);
                assert_eq!(properties(rows[0].node).nth(shape).unwrap().value, 0.);
            });
            schema_session_destroy(graph);
        }
    }

    #[test]
    fn pocket_cursor_crosses_branches_and_yields_the_viewport_on_exit() {
        use crate::bridge::{schema_session_create, schema_session_destroy};
        unsafe {
            let graph = schema_session_create();
            (*graph).shared.with_session(|session| {
                let mut project = session.document().clone();
                let id = project.fixtures[0].id.clone();
                project.content.get_mut(&id).unwrap()[0] = Some(scenic::parse(
                    "name: Cursor\nstack:\n  Combine.Add:\n    in:\n      - Modify.Value.Clamp:\n          in:\n            - Create.Value.Constant: {}\n      - Create.Value.Constant: {}\n",
                ).unwrap());
                session.replace(0, project).unwrap();
            });
            let mut cell = [0_usize; 4];
            schema_session_pocket_cursor(graph, 0, 1, 0, -1, &mut cell);
            assert_eq!(cell[0], 1);
            schema_session_pocket_cursor(graph, 0, 1, 0, 1, &mut cell);
            assert_eq!(cell[0], 3);
            schema_session_pocket_cursor(graph, 0, 3, 0, 3, &mut cell);
            assert_eq!((cell[0], cell[1], cell[3]), (0, 1, 3));
            schema_session_pocket_cursor(graph, 0, 0, 2, -2, &mut cell);
            assert_eq!(cell[2], 0);
            assert!((*graph).shared.with_session(|session| session.pocket_cursor.is_none()));
            schema_session_destroy(graph);
        }
    }

    #[test]
    fn pocket_pages_count_visible_blocks_and_accept_an_empty_stack() {
        use crate::bridge::{schema_session_create, schema_session_destroy};
        unsafe {
            let graph = schema_session_create();
            assert!(!graph.is_null());
            (*graph).shared.with_session(|session| {
                session.add_fixture().unwrap();
                let mut project = session.document().clone();
                let first = project.fixtures[0].id.clone();
                let second = project.fixtures[1].id.clone();
                project.content.get_mut(&first).unwrap()[0] = Some(scenic::parse(
                    "name: Fold\nstack:\n  Combine.Add:\n    in:\n      - Modify.Value.Clamp:\n          in:\n            - Create.Value.Constant: {}\n      - Create.Value.Constant: {}\n",
                ).unwrap());
                project.content.get_mut(&second).unwrap()[0] = None;
                session.replace(session.revision(), project).unwrap();
                let branch = stack_rows(session, 0)[1].node.id;
                session.folded_branches.insert((0, branch));
            });
            let mut blocks = [0_u32; 64];
            assert_eq!(schema_session_pocket_blocks(graph, 0, 2, &mut blocks), 3);
            assert_eq!(&blocks[..3], &[0, 1, 3]);
            assert_eq!(schema_session_pocket_blocks(graph, 1, 0, &mut blocks), 0);
            schema_session_destroy(graph);
        }
    }

    #[test]
    fn folding_hides_only_descendants_and_preserves_native_block_indices() {
        let mut session = Session::new().unwrap();
        let mut project = session.document().clone();
        let id = project.fixtures[0].id.clone();
        project.content.get_mut(&id).unwrap()[0] = Some(scenic::parse(
            "name: Folding\nstack:\n  Combine.Add:\n    in:\n      - Modify.Value.Clamp:\n          in:\n            - Create.Value.Constant: {}\n      - Create.Value.Constant: {}\n"
        ).unwrap());
        session.replace(0, project).unwrap();
        let branch = stack_rows(&session, 0)[1].node.id;
        session.folded_branches.insert((0, branch));
        let layout = session.grid_layout(0, 1, GridView::Compact).unwrap();
        assert_eq!(layout.cards.iter().map(|card| card.block).collect::<Vec<_>>(), vec![0, 1, 3]);
        assert_eq!(layout.cards[0].width, 2);
        assert_eq!(session.input_marker(0, 1, 0, GridView::Compact), 0);
        assert_eq!(session.grid_layout(0, 2, GridView::Compact).unwrap().selection.block, 1);
        session.folded_branches.clear();
        let unfolded = session.grid_layout(0, 1, GridView::Compact).unwrap();
        assert_eq!(unfolded.cards.len(), 4);
        assert_eq!(GridView::Compact.size(), (6, 7));
    }

    #[test]
    fn macro_driver_reverses_range_and_clear_holds_the_current_value() {
        let mut session = Session::new().unwrap();
        let mut project = session.document().clone();
        let fixture = project.fixtures[0].id.clone();
        project.content.get_mut(&fixture).unwrap()[0] = Some(scenic::parse(
            "name: Driver\nstack:\n  Create.Value.Constant: {Value: 0.4}\n"
        ).unwrap());
        session.replace(0, project).unwrap();
        session.set_macro_driver(0, 0, 0, 1, 0.8, 0.2).unwrap();
        assert_eq!(session.macro_driver(0, 0, 0), [2., 1., 0.8, 0.2, 0., 1.]);
        assert!(session.edit_grid_property(0, 0, 0, 0.9, true).is_err());
        let mut macros = [0.; 8];
        macros[1] = 0.25;
        session.tick_inputs([0.; crate::METERS], [0.; crate::METERS], macros, 0.03, crate::ClockInput::default()).unwrap();
        let before = session.tick_inputs([0.; crate::METERS], [0.; crate::METERS],
            macros, 0.03, crate::ClockInput::default()).unwrap()[0];
        assert!((i16::from(before) - 166).abs() <= 1, "Expected 166, got {before}");
        session.clear_macro_driver(0, 0, 0).unwrap();
        macros[1] = 1.;
        session.tick_inputs([0.; crate::METERS], [0.; crate::METERS], macros, 0.03, crate::ClockInput::default()).unwrap();
        let held = session.tick_inputs([0.; crate::METERS], [0.; crate::METERS],
            macros, 0.03, crate::ClockInput::default()).unwrap()[0];
        assert_eq!(held, before);
        session.undo_macro_clear().unwrap();
        session.tick_inputs([0.; crate::METERS], [0.; crate::METERS], macros, 0.03, crate::ClockInput::default()).unwrap();
        let restored = session.tick_inputs([0.; crate::METERS], [0.; crate::METERS],
            macros, 0.03, crate::ClockInput::default()).unwrap()[0];
        assert_eq!(restored, 51);
    }

    #[test]
    fn custom_driver_range_survives_scope_edits_and_project_round_trip() {
        let mut session = Session::new().unwrap();
        let mut project = session.document().clone();
        let fixture = project.fixtures[0].id.clone();
        project.content.get_mut(&fixture).unwrap()[0] = Some(scenic::parse(
            "name: Driver\nstack:\n  Create.Value.Constant:\n    Value:\n      Create.Value.Constant: {Value: 0.25}\n"
        ).unwrap());
        session.replace(0, project).unwrap();
        let owner = stack_rows(&session, 0)[0].node.id;
        let driver = stack_rows(&session, 0)[0].node.drivers["Value"].id;
        session.set_driver_range(0, 0, 0, 0.8, 0.2).unwrap();
        session.enter_driver(0, 0, 0).unwrap();
        assert_eq!(stack_rows(&session, 0)[0].node.id, driver);
        session.edit_grid_property(0, 0, 0, 0.5, true).unwrap();
        assert_eq!(session.leave_driver(0), Some((0, 0)));
        assert_eq!(stack_rows(&session, 0)[0].node.id, owner);
        let saved = serde_json::to_vec(session.document()).unwrap();
        session.restore(serde_json::from_slice(&saved).unwrap()).unwrap();
        assert_eq!(session.macro_driver(0, 0, 0)[2..4], [0.8, 0.2]);
        for _ in 0..2 {
            session.tick_inputs([0.; crate::METERS], [0.; crate::METERS],
                [0.; 8], 0.03, crate::ClockInput::default()).unwrap();
        }
        assert_eq!(session.engine.current_snapshot().universes[&crate::UNIVERSE][0], 128);
        session.clear_macro_driver(0, 0, 0).unwrap();
        session.tick_inputs([0.; crate::METERS], [0.; crate::METERS],
            [0.; 8], 0.03, crate::ClockInput::default()).unwrap();
        assert_eq!(session.engine.current_snapshot().universes[&crate::UNIVERSE][0], 128);
        session.undo_macro_clear().unwrap();
        assert_eq!(session.macro_driver(0, 0, 0)[2..4], [0.8, 0.2]);
    }

    #[test]
    fn audio_starter_range_survives_wrapping_and_pocket_edits() {
        let mut session = Session::new().unwrap();
        let mut project = session.document().clone();
        let fixture = project.fixtures[0].id.clone();
        project.content.get_mut(&fixture).unwrap()[0] = Some(scenic::parse(
            "name: Driver\nstack:\n  Create.Value.Constant: {Value: 0.4}\n"
        ).unwrap());
        session.replace(0, project).unwrap();
        session.attach_driver(0, 0, 0, 0, Some(1)).unwrap();
        session.set_driver_range(0, 0, 0, 0.2, 0.8).unwrap();
        session.bind_pocket_endpoint(0, 0, 0, 0, 1).unwrap();
        session.enter_driver(0, 0, 0).unwrap();
        assert!(session.driver_breadcrumb(0).ends_with("∿ Value"));
        let driver = stack_rows(&session, 0)[0].node.id;
        let clamp = catalog_index("Modify.Value.Clamp").unwrap();
        session.local_edit(0, 0, 0, clamp, 2, 0., 0).unwrap();
        assert_eq!(stack_rows(&session, 0)[1].node.id, driver);
        session.local_edit(0, 0, 0, 0, 3, 0., 0).unwrap();
        assert_eq!(stack_rows(&session, 0)[0].node.id, driver);
        let mut position = 0.;
        session.move_pocket(0, &mut position, 127, false).unwrap();
        assert_eq!(session.macro_driver(0, usize::MAX, 0)[2..4], [0.2, 1.0]);
        let field = properties(stack_rows(&session, 0)[0].node)
            .position(|value| value.name == "Decay").unwrap();
        let constant = catalog_index("Create.Value.Constant").unwrap();
        session.attach_driver(0, 0, field, constant, None).unwrap();
        session.enter_driver(0, 0, field).unwrap();
        assert!(session.driver_breadcrumb(0).ends_with("∿ Decay"));
        session.set_driver_range(0, usize::MAX, 0, 0.3, 0.6).unwrap();
        assert_eq!(session.leave_driver(0), Some((0, field)));
        assert_eq!(session.macro_driver(0, usize::MAX, 0)[2..4], [0.2, 1.0]);
        assert_eq!(session.macro_driver(0, 0, field)[2..4], [0.3, 0.6]);

        let owner = session.document().content[&fixture][0].as_ref().unwrap().root.id;
        session.apply_native(Command::SetDriver {
            fixture, layer: 0, node: owner, key: "Value".into(), driver: None,
        }).unwrap();
        assert_eq!(session.repair_driver_scope(0), Some((0, 0)));
        assert!(session.driver_breadcrumb(0).is_empty());
        assert!(session.resolve_pocket(0).is_none());
    }

    #[test]
    fn fixture_reference_choices_save_ids_and_keep_legacy_names_readable() {
        for behavior in ["Create.Copycat", "Create.Reference.Fixture"] {
            let mut session = Session::new().unwrap();
            session.add_fixture().unwrap();
            let mut project = session.document().clone();
            let owner = project.fixtures[0].id.clone();
            let target = project.fixtures[1].clone();
            let stack = scenic::parse(&format!(
                "name: Reference\nstack:\n  {behavior}: {{Fixture: '{}'}}\n", target.name
            )).unwrap();
            project.content.get_mut(&owner).unwrap()[0] = Some(stack);
            session.replace(session.revision(), project).unwrap();
            let field = properties(stack_rows(&session, 0)[0].node)
                .position(|property| property.name == "Fixture").unwrap();
            assert_eq!(session.label(20, 0, 0, field, 0), target.name);
            assert_eq!(session.label(23, 0, 0, field, 2), target.name);
            session.edit_grid_property(0, 0, field, 1., false).unwrap();
            assert_eq!(stack_rows(&session, 0)[0].node.properties["Fixture"], target.id);
            let saved = serde_json::to_vec(session.document()).unwrap();
            session.restore(serde_json::from_slice(&saved).unwrap()).unwrap();
            assert_eq!(session.label(20, 0, 0, field, 0), target.name);
        }
    }

    #[test]
    fn copycat_renders_the_selected_fixture_directly_and_through_a_reference_block() {
        for specify_via_child in [false, true] {
            let mut session = Session::new().unwrap();
            session.add_fixture().unwrap();
            let mut project = session.document().clone();
            let source = project.fixtures[0].id.clone();
            let receiver = project.fixtures[1].id.clone();
            project.content.get_mut(&source).unwrap()[0] = Some(scenic::parse(
                "name: Source\nstack:\n  Create.Value.Constant: {Value: 0.4}\n",
            ).unwrap());
            let stack = if specify_via_child {
                "name: Copy\nstack:\n  Create.Copycat:\n    Layer: 0\n    in:\n      - Create.Reference.Fixture: {}\n"
            } else {
                "name: Copy\nstack:\n  Create.Copycat: {Layer: 0}\n"
            };
            project.content.get_mut(&receiver).unwrap()[0] = Some(scenic::parse(stack).unwrap());
            session.replace(session.revision(), project).unwrap();
            let tree = stack_rows(&session, 1);
            let block = tree.iter().position(|row| row.node.behavior == if specify_via_child {
                "Create.Reference.Fixture"
            } else { "Create.Copycat" }).unwrap();
            let field = properties(tree[block].node).position(|property| property.name == "Fixture").unwrap();
            session.edit_grid_property(1, block, field, 1., true).unwrap();
            let frame = session.tick([0.; crate::METERS], [0.; crate::METERS], 0.03).unwrap();
            assert_eq!(&frame[..2], &[102, 102]);
        }
    }

    #[test]
    fn native_color_edit_updates_rgb_pixels_and_survives_restore() {
        let mut session = Session::new().unwrap();
        let mut document = session.document().clone();
        let fixture = &mut document.fixtures[0];
        fixture.address = 10;
        fixture.model = FixtureModel::Rgb;
        fixture.pixel_positions.resize(2, [0.; 3]);
        document.content.get_mut(&fixture.id).unwrap()[0] = Some(scenic::parse(
            "name: Test color\nstack:\n  Create.Color.Color: {Color: '#ffffff'}\n",
        ).unwrap());
        session.replace(0, document).unwrap();

        // Older XPJs can omit the newly introduced property entirely.
        let mut legacy = session.document().clone();
        legacy.content.get_mut(&legacy.fixtures[0].id).unwrap()[0].as_mut().unwrap()
            .root.properties.remove("Dim by incoming value");
        session.restore(legacy).unwrap();
        assert_eq!(session.label(19, 0, 0, 1, 0), "Dim by incoming value");
        assert_eq!(session.label(20, 0, 0, 1, 0), "Off");
        assert_eq!(session.grid_color(0, 0, 0), Some(0xffffffff));
        assert!(session.edit_grid_property(0, 0, 0, 0.5, false).is_err());
        session.edit_grid_color(0, 0, 0, 0x1276c4ff, 1).unwrap();
        assert!(session.edit_grid_color(0, 0, 0, 0xff0000ff, 1).is_err());
        assert_eq!(session.label(20, 0, 0, 0, 0), "#1276C4");
        let mut restored = Session::new().unwrap();
        restored.restore(session.document().clone()).unwrap();
        assert_eq!(restored.grid_color(0, 0, 0), Some(0x1276c4ff));
        let levels = restored.tick([0.; crate::METERS], [0.; crate::METERS], 0.03).unwrap();
        assert_eq!(&levels[9..15], &[0x12, 0x76, 0xc4, 0x12, 0x76, 0xc4]);
    }

    #[test]
    fn fixture_patch_edits_are_atomic_and_preserve_existing_pixels() {
        let mut session = Session::new().unwrap();
        session.add_fixture().unwrap();
        let revision = session.revision();
        let original = session.document().clone();
        let failure = session.set_fixture_patch(0, 1, 1, 2).unwrap_err();
        assert!(failure.starts_with("Channel collision"));
        assert_eq!(session.revision(), revision);
        assert_eq!(session.document().fixtures[0].model, original.fixtures[0].model);

        let start = original.fixtures[0].pixel_positions[0];
        session.set_fixture_patch(0, 10, 1, 2).unwrap();
        let fixture = &session.document().fixtures[0];
        assert_eq!(fixture.address, 10);
        assert_eq!(fixture.model, FixtureModel::Rgb);
        assert_eq!(fixture.pixel_positions, vec![start, [start[0] + 1., start[1], start[2]]]);

        let failure = session.set_fixture_patch(0, 508, 1, 2).unwrap_err();
        assert!(failure.starts_with("Invalid channel range"));
        assert_eq!(session.revision(), revision + 1);
        assert_eq!(session.document().fixtures[0].address, 10);
        session.set_fixture_patch(0, 10, 3, 2).unwrap();
        let fixture = &session.document().fixtures[0];
        assert_eq!(fixture.dmx_model.as_deref(), Some("uv-cob"));
        assert_eq!(session.document().footprint(fixture).unwrap(), 4);
        assert!(session.set_fixture_patch(0, 10, 4, 1).is_err());
        assert_eq!(session.revision(), revision + 2);
    }

    #[test]
    fn fixture_scene_round_trip_renders_three_footprints() {
        let mut session = Session::new().unwrap();
        session.add_fixture().unwrap();
        let third = session.add_fixture().unwrap();
        assert_eq!(third, 2);
        session.set_fixture_patch(1, 41, 1, 8).unwrap();
        session.set_fixture_patch(third, 101, 2, 1).unwrap();
        session.set_scene_position(third, 5, 1).unwrap();
        let mut saved = session.document().clone();
        assert!(session.set_fixture_patch(third, 64, 2, 1).is_err());
        assert_eq!(session.document(), &saved);
        for (index, fixture) in saved.fixtures.iter().enumerate() {
            let stack = saved.content.get_mut(&fixture.id).unwrap()[0].as_mut().unwrap();
            stack.root.properties.insert("Slot".into(), serde_json::json!(index + 1));
        }
        session.restore(serde_json::from_str(&serde_json::to_string(&saved).unwrap()).unwrap()).unwrap();
        assert_eq!(session.document().fixtures[2].position, saved.fixtures[2].position);
        let mut peaks = [0.; crate::METERS];
        peaks[1..4].copy_from_slice(&[0.2, 0.5, 0.8]);
        let frame = session.tick(peaks, peaks, 0.03).unwrap();
        assert_eq!(frame[0], 51);
        assert!(frame[40..64].iter().all(|&channel| channel > 0));
        assert!(frame[100..104].iter().any(|&channel| channel > 0));
        assert_ne!(frame[40], frame[100..104].iter().copied().max().unwrap());
        assert_eq!(frame[64], 0);
    }

    #[test]
    fn branch_reorder_uses_the_selected_input_gap() {
        let mut session = Session::new().unwrap();
        let stack = scenic::parse("name: Ordered\nstack:\n  Combine.Add:\n    in:\n      - Create.Value.Constant: {Value: 0.1}\n      - Create.Value.Constant: {Value: 0.2}\n      - Create.Value.Constant: {Value: 0.3}\n").unwrap();
        let fixture = session.document().fixtures[0].id.clone();
        let ids: Vec<_> = stack.root.children.iter().map(|node| node.id).collect();
        session.apply_native(Command::ReplaceLayer { fixture, layer: 0, stack: Some(stack) }).unwrap();
        let revision = session.revision();
        assert_eq!(session.move_branch_to_gap(0, ids[0], 0, 3, revision).unwrap(), 3);
        assert_eq!(stack_rows(&session, 0)[1..].iter().map(|row| row.node.id).collect::<Vec<_>>(),
                   vec![ids[1], ids[2], ids[0]]);
        assert!(session.move_branch_to_gap(0, ids[0], 0, 0, revision).is_err());
        assert_eq!(session.undo_branch(0).unwrap(), 1);
        assert_eq!(stack_rows(&session, 0)[1..].iter().map(|row| row.node.id).collect::<Vec<_>>(), ids);
    }

    #[test]
    fn exchange_keeps_block_identity_inputs_and_compatible_properties() {
        let mut session = Session::new().unwrap();
        let add = scenic::catalog().iter().position(|item| item.key == "Combine.Add").unwrap();
        session.local_edit(0, 0, 0, add, 2, 0., 0).unwrap();
        let root = stack_rows(&session, 0)[0].node.clone();
        let gain = catalog_index("Plugin.mpc.Gain").unwrap();
        assert_eq!(session.local_edit(0, 0, 0, gain, 12, 0., 0).unwrap(), 0);
        let tree = stack_rows(&session, 0);
        assert_eq!(tree[0].node.id, root.id);
        assert_eq!(tree[0].node.children, root.children);
        assert_eq!(tree[0].node.behavior, "Plugin.mpc.Gain");
        session.edit_grid_property(0, 0, 0, 2.5, true).unwrap();
        let mut peak = [0.; crate::METERS];
        peak[0] = 0.2;
        assert_eq!(session.tick(peak, [0.; crate::METERS], 0.03).unwrap()[0], 128);
    }

    #[test]
    fn lifting_an_input_wraps_only_the_selected_branch() {
        let mut session = Session::new().unwrap();
        let mut doc = session.document().clone();
        let fixture = &doc.fixtures[0].id;
        doc.content.get_mut(fixture).unwrap()[0] = Some(scenic::parse(
            "name: Lift\nstack:\n  Combine.Add:\n    in:\n      - Create.Value.Constant: {Value: 0.1}\n      - Combine.Multiply:\n          in:\n            - Create.Value.Constant: {Value: 0.2}\n            - Create.Value.Constant: {Value: 0.3}\n      - Create.Value.Constant: {Value: 0.4}\n",
        ).unwrap());
        session.replace(0, doc).unwrap();
        let before = stack_rows(&session, 0)[0].node.clone();
        let gain = catalog_index(GAIN).unwrap();
        let selection = session.local_edit(0, 0, 1, gain, LIFT_INPUT_EDIT, 0., 0).unwrap();
        let edited = stack_rows(&session, 0);
        let inputs = &edited[0].node.children;
        assert_eq!(inputs.len(), 3);
        assert_eq!(inputs[0], before.children[0]);
        assert_eq!(inputs[2], before.children[2]);
        assert_eq!(inputs[1].behavior, GAIN);
        assert_eq!(inputs[1].children, [before.children[1].clone()]);
        assert_eq!(edited[selection].node.id, inputs[1].id);
    }

    #[test]
    fn sync_oscillator_uses_host_beats_and_free_mode_uses_seconds() {
        let mut session = Session::new().unwrap();
        let lfo = catalog_index("Plugin.mpc.LFO").unwrap();
        session.local_edit(0, 0, 0, lfo, 12, 0., 0).unwrap();
        session.edit_grid_property(0, 0, 0, 2.0, true).unwrap();
        session.edit_grid_property(0, 0, 1, 1.0, true).unwrap();
        let silent = [0.; crate::METERS];
        let output = session.tick_clock(silent, silent, 0.01, crate::ClockInput {
            beats: Some(1.), bpm: Some(120.), playing: true
        }).unwrap();
        assert_eq!(output[0], 128);
        session.edit_grid_property(0, 0, 2, 2.0, true).unwrap();
        let output = session.tick_clock(silent, silent, 0.01, crate::ClockInput {
            beats: Some(0.5), bpm: Some(120.), playing: true
        }).unwrap();
        assert!((127..=128).contains(&output[0]));
        session.edit_grid_property(0, 0, 2, 0.0, true).unwrap();
        session.edit_grid_property(0, 0, 1, 0.0, true).unwrap();
        let output = session.tick_clock(silent, silent, 0.02, crate::ClockInput {
            beats: Some(1.), bpm: Some(120.), playing: true
        }).unwrap();
        assert!(output[0] < 8);

        let clock = catalog_index(CLOCK).unwrap();
        session.local_edit(0, 0, 0, clock, 12, 0., 0).unwrap();
        let output = session.tick_clock(silent, silent, 0.01, crate::ClockInput {
            beats: Some(2.25), bpm: Some(120.), playing: true
        }).unwrap();
        assert_eq!(output[0], 64);
    }

    #[test]
    fn input_marker_tracks_true_gaps_in_both_grid_sizes() {
        let mut session = Session::new().unwrap();
        let mut doc = session.document().clone();
        let fixture = &doc.fixtures[0].id;
        doc.content.get_mut(fixture).unwrap()[0] = Some(scenic::parse(
            "name: Gaps\nstack:\n  Combine.Add:\n    in:\n      - Create.Value.Constant\n      - Combine.Add:\n          in:\n            - Create.Value.Constant\n            - Create.Value.Constant\n            - Create.Value.Constant\n",
        ).unwrap());
        session.replace(0, doc).unwrap();
        assert_eq!(session.input_marker(0, 0, 0, GridView::Detail), 19);
        assert_eq!(session.input_marker(0, 0, 1, GridView::Detail), 21);
        assert_eq!(session.input_marker(0, 0, 2, GridView::Detail), 27); // Beyond right edge.
        assert_eq!(session.input_marker(0, 0, 2, GridView::Overview), 53);
        assert_eq!(session.input_marker(0, 1, 0, GridView::Detail), 11); // Empty input row.
    }

    #[test]
    fn native_grid_reserves_the_child_columns_and_keeps_the_parent_intact() {
        let session = Session::new().unwrap();
        let doc = session.document();
        let project = &doc.fixtures[0];
        let stack = scenic::parse("name: Grid\nstack:\n  Combine.Add:\n    in:\n      - Modify.Value.Clamp:\n          in:\n            - Create.Value.Audio.PeakPower\n      - Create.Value.Constant: {}\n").unwrap();
        let mut doc = doc.clone();
        doc.content.get_mut(&project.id).unwrap()[0] = Some(stack);
        let mut session = session;
        session.replace(session.revision(), doc).unwrap();
        let grid = session.grid(0, 1);
        assert_eq!(grid.map(|c| c.map(|c| (c.block, c.width, c.studs))), [
            Some((2, 1, 0)), None, None,
            Some((1, 1, 1)), Some((3, 1, 0)), None,
            Some((0, 2, 0b00101)), None, None,
        ]);
    }

    #[test]
    fn viewport_studs_use_the_real_child_centres_when_a_branch_is_clipped() {
        let mut session = Session::new().unwrap();
        let mut doc = session.document().clone();
        let fixture = &doc.fixtures[0].id;
        doc.content.get_mut(fixture).unwrap()[0] = Some(scenic::parse(
            "name: Ports\nstack:\n  Combine.Add:\n    in:\n      - Create.Value.Constant\n      - Combine.Add:\n          in:\n            - Create.Value.Constant\n            - Create.Value.Constant\n            - Create.Value.Constant\n",
        ).unwrap());
        session.replace(0, doc).unwrap();
        let left = session.grid(0, 0);
        assert_eq!(left[6].unwrap().studs, 0b10001);
        assert_eq!(left[6].unwrap().socket, Some(3));
        assert_eq!(session.label(38, 0, 0, 0, 0), "Add");
        assert_eq!(session.label(38, 0, 5, 0, 0), "Add");
        assert_eq!(session.label(24, 0, 0, 0, 16), "Add");
        assert_eq!(left[4].unwrap().socket, Some(2));
        let panned = session.grid(0, 5);
        assert_eq!(panned[6].unwrap().studs, 0b00100);
        assert_eq!(panned[6].unwrap().socket, Some(1));
        assert_eq!(panned[3].unwrap().socket, Some(2));
    }

    #[test]
    fn compact_grid_shows_four_columns_and_preserves_real_connectors_at_the_clip() {
        let mut session = Session::new().unwrap();
        let mut doc = session.document().clone();
        doc.content.get_mut(&doc.fixtures[0].id).unwrap()[0] = Some(scenic::parse(
            "name: Wide\nstack:\n  Combine.Add:\n    in:\n      - Create.Value.Constant\n      - Create.Value.Constant\n      - Create.Value.Constant\n      - Create.Value.Constant\n      - Create.Value.Constant\n",
        ).unwrap());
        session.replace(0, doc).unwrap();
        let view = session.grid_view(0, 0, GridView::Overview, false);
        let root = view[16].unwrap();
        assert_eq!((root.width, root.clip, root.socket, root.studs), (4, 2, Some(4), 0b1010101));
        assert_eq!(view[12..16].iter().flatten().count(), 4);

        let panned = session.grid_view(0, 5, GridView::Overview, false);
        assert_eq!(panned[16].unwrap().clip, 1);
        assert_eq!(panned[16].unwrap().socket, Some(2));
        assert_eq!(panned[12].unwrap().block, 2);
        assert_eq!(panned[15].unwrap().block, 5);
    }

    #[test]
    fn preview_projects_only_the_two_rows_touching_the_viewport() {
        use GridView::Detail;
        let mut session = Session::new().unwrap();
        let clamp = scenic::catalog().iter().position(|item| item.key == "Modify.Value.Clamp").unwrap();
        for _ in 0..7 {
            session.local_edit(0, 0, 0, clamp, 2, 0., 0).unwrap();
        }
        let view = session.grid_view(0, 5, Detail, true);
        assert_eq!(view.iter().flatten().map(|card| card.block).collect::<Vec<_>>(), [6, 5, 4, 3, 2]);
        assert!(session.grid_view(0, 0, Detail, true)[12..].iter().all(Option::is_none));
    }

    #[test]
    fn visible_overview_and_compact_cards_have_their_titles() {
        let session = Session::new().unwrap();
        for (view, kind) in [(GridView::Overview, 24), (GridView::Compact, 28)] {
            let (columns, rows) = view.size();
            let projected = session.grid_view(0, 0, view, true);
            let mut titled = 0;
            for cell in 0..columns * rows {
                let label = session.label(kind, 0, 0, 0, cell);
                if let Some(card) = projected[cell + columns] {
                    assert_eq!(label, grid_name(&card.node.behavior), "cell {cell}");
                    titled += 1;
                } else {
                    assert!(label.is_empty(), "cell {cell}: {label}");
                }
            }
            assert!(titled > 0);
        }
    }

    #[test]
    fn grid_feedback_uses_each_cards_actual_output_and_distinguishes_zero() {
        let mut session = Session::new().unwrap();
        let mut doc = session.document().clone();
        let fixture = &doc.fixtures[0].id;
        doc.content.get_mut(fixture).unwrap()[0] = Some(scenic::parse(
            "name: Feedback\nstack:\n  Combine.Add:\n    in:\n      - Create.Value.Constant: {Value: 0.25}\n      - Create.Value.Constant: {Value: 0}\n",
        ).unwrap());
        session.replace(0, doc).unwrap();
        session.tick([0.; crate::METERS], [0.; crate::METERS], 0.03).unwrap();
        assert_eq!(session.grid_feedback(0, 1, GridView::Detail)[..GRID_CELLS], [0, 0, 0, 9, 1, 0, 9, 0, 0]);
    }

    #[test]
    fn neighboring_cards_show_their_own_values_after_an_edit() {
        let mut session = Session::new().unwrap();
        let mut doc = session.document().clone();
        let fixture = &doc.fixtures[0].id;
        doc.content.get_mut(fixture).unwrap()[0] = Some(scenic::parse(
            "name: Card values\nstack:\n  Combine.Add:\n    in:\n      - Create.Value.Constant: {Value: 0.25}\n      - Create.Value.Constant: {Value: 0}\n",
        ).unwrap());
        session.replace(0, doc).unwrap();
        assert_eq!(session.label(48 + 3, 0, 1, 0, 0), "Value 0.25");
        assert_eq!(session.label(48 + 4, 0, 1, 0, 0), "Value 0.00");
        assert_eq!(session.label(48 + 6, 0, 1, 0, 0), "");
        session.edit_grid_property(0, 1, 0, 0.75, true).unwrap();
        assert_eq!(session.label(48 + 3, 0, 1, 0, 0), "Value 0.75");
    }

    #[test]
    fn macro_source_exposes_eight_selectable_lanes() {
        let mut session = Session::new().unwrap();
        let macro_source = catalog_index("Plugin.mpc.Macro").expect("Macro source is in the Create picker");
        session.local_edit(0, 0, 0, macro_source, 12, 0., 0).unwrap();
        assert_eq!(session.label(20, 0, 0, 0, 0), "Macro 1");
        assert_eq!(session.label(23, 0, 0, 0, 7), "Macro 8");
        let mut macros = [0.; 8];
        macros[0] = 0.2;
        macros[7] = 0.75;
        let silence = [0.; crate::METERS];
        assert_eq!(session.tick_inputs(silence, silence, macros, 0.03, crate::ClockInput::default()).unwrap()[0], 51);
        session.edit_grid_property(0, 0, 0, 1.0, false).unwrap();
        assert_eq!(session.label(20, 0, 0, 0, 0), "Macro 8");
        assert_eq!(session.tick_inputs(silence, silence, macros, 0.03, crate::ClockInput::default()).unwrap()[0], 191);
        macros[7] = 0.4;
        assert_eq!(session.tick_inputs(silence, silence, macros, 0.03, crate::ClockInput::default()).unwrap()[0], 102);
    }

    #[test]
    fn enum_ruler_names_each_choice_independently_of_selection() {
        let mut session = Session::new().unwrap();
        let lfo = catalog_index(HOST_LFO).unwrap();
        session.local_edit(0, 0, 0, lfo, 12, 0., 0).unwrap();
        assert_eq!(session.label(23, 0, 0, 1, 0), "Off");
        assert_eq!(session.label(23, 0, 0, 1, 1), "On");
        assert_eq!(session.label(23, 0, 0, 2, 1), "Triangle");
        assert_eq!(session.label(23, 0, 0, 2, 3), "");
    }

    #[test]
    fn quiet_positive_values_and_rotations_have_distinct_activity() {
        assert_eq!(activity_frame(&Bank { value: Some(0.001), ..Bank::default() }), 2);
        assert_eq!(activity_frame(&Bank { rotation: Some([0., 0.5, 0.]), ..Bank::default() }), 32);
        assert_eq!(activity_frame(&Bank::default()), 0);
    }

    #[test]
    fn native_property_changes_the_selected_block_and_slot_insertion_keeps_order() {
        let mut session = Session::new().unwrap();
        let mut doc = session.document().clone();
        doc.content.get_mut(&doc.fixtures[0].id).unwrap()[0] = Some(scenic::parse(
            "name: Controls\nstack:\n  Combine.Add:\n    in:\n      - Create.Value.Constant: {Value: 0.25}\n",
        ).unwrap());
        session.replace(0, doc).unwrap();
        assert_eq!(session.label(19, 0, 1, 0, 0), "Value");
        session.edit_grid_property(0, 1, 0, 0.5, false).unwrap();
        assert_eq!(session.label(20, 0, 1, 0, 0), "0.50");
        let invert = scenic::catalog().iter().position(|item| item.key == "Modify.Value.Invert").unwrap();
        assert_eq!(session.local_edit(0, 0, 0, invert, 11, 0., 0).unwrap(), 1);
        assert_eq!(session.label(17, 0, 1, 0, 0), "Invert");
        assert_eq!(session.label(20, 0, 2, 0, 0), "0.50");
    }

    #[test]
    fn moving_a_branch_keeps_ids_and_rejects_cycles() {
        let mut session = Session::new().unwrap();
        let mut doc = session.document().clone();
        let fixture = doc.fixtures[0].id.clone();
        doc.content.get_mut(&fixture).unwrap()[0] = Some(scenic::parse(
            "name: Move\nstack:\n  Combine.Add:\n    in:\n      - Modify.Value.Clamp:\n          in:\n            - Create.Value.Constant\n      - Modify.Value.Invert\n",
        ).unwrap());
        session.replace(0, doc).unwrap();
        let source = stack_rows(&session, 0)[1].node.id;
        let child = stack_rows(&session, 0)[2].node.id;
        assert!(session.move_branch(0, source, 2, 1).is_err());
        let selected = session.move_branch(0, source, 3, 1).unwrap();
        let tree = stack_rows(&session, 0);
        assert_eq!(tree[selected].node.id, source);
        assert_eq!(tree[selected].node.children[0].id, child);
        assert_eq!(tree[selected].parent.unwrap().behavior, "Modify.Value.Invert");
    }

    #[test]
    fn grid_keeps_three_inputs_visible_and_can_follow_both_horizontal_edges() {
        let mut session = Session::new().unwrap();
        let mut doc = session.document().clone();
        doc.content.get_mut(&doc.fixtures[0].id).unwrap()[0] = Some(scenic::parse(
            "name: Wide\nstack:\n  Combine.Add:\n    in:\n      - Create.Value.Constant\n      - Create.Value.Constant\n      - Create.Value.Constant\n      - Create.Value.Constant\n      - Create.Value.Constant\n",
        ).unwrap());
        session.replace(0, doc).unwrap();
        assert_eq!(session.grid(0, 0)[3..6].iter().flatten().count(), 3);
        let right = session.grid_neighbor(0, 0, 1, GridView::Detail).unwrap();
        assert_eq!(right, 4);
        assert!(session.grid_neighbor(0, right, 0, GridView::Detail).is_some());
        assert!(session.grid_neighbor(0, right, 1, GridView::Detail).is_none());
    }

    #[test]
    fn picker_subcategories_cover_each_family_and_include_audio_meters() {
        for family in 0..4 {
            let all = catalog_items(family, 0);
            let filtered: Vec<_> = (1..subcategory_count(family))
                .flat_map(|group| catalog_items(family, group).iter().copied())
                .collect();
            assert_eq!(filtered.len(), all.len());
            let members: std::collections::BTreeSet<_> = filtered.into_iter().collect();
            assert_eq!(members, all.iter().copied().collect());
        }
        let audio = (1..subcategory_count(0))
            .find(|&group| subcategory_label(0, group) == Some("Audio")).unwrap();
        assert!(catalog_items(0, audio).contains(&catalog_index("Create.Value.Audio.PeakPower").unwrap()));
        assert!(!catalog_items(0, audio).contains(&catalog_index("Create.Value.Constant").unwrap()));
        assert!(catalog_items(0, usize::MAX).is_empty());
    }

    #[test]
    fn native_picker_categories_partition_the_catalog() {
        let mut choices = std::collections::BTreeSet::new();
        for family in 0..4 {
            let mut offset = 0;
            loop {
                let index = schema_session_grid_catalog(family, 0, offset);
                let Some(key) = catalog_key(index) else { break };
                assert_eq!(catalog_family(key), family);
                assert!(choices.insert(index), "duplicate picker row");
                offset += 1;
            }
            assert!(offset > 0);
        }
        assert_eq!(choices.len(), schema_session_catalog_size());
    }

    #[test]
    fn stack_rows_refresh_after_wrapping_and_leave_unused_rows_blank() {
        let mut session = Session::new().unwrap();
        let clamp = scenic::catalog().iter().position(|item| item.key == "Modify.Value.Clamp").unwrap();
        assert_eq!(session.label(6, 0, 0, 0, clamp), "> PeakPower");
        assert_eq!(session.label(7, 0, 0, 0, clamp), "");
        session.local_edit(0, 0, 0, clamp, 2, 0.0, 1).unwrap();
        assert_eq!(session.label(6, 0, 1, 0, clamp), "· Clamp");
        assert_eq!(session.label(7, 0, 1, 0, clamp), ">   PeakPower");
        for _ in 0..4 {
            session.local_edit(0, 0, 0, clamp, 2, 0.0, 1).unwrap();
        }
        assert_eq!(session.label(6, 0, 5, 0, clamp), ">           PeakPower");
        assert_eq!(session.label(7, 0, 5, 0, clamp), "");
    }

    #[test]
    fn native_move_swaps_siblings_and_preserves_their_subtrees() {
        let mut session = Session::new().unwrap();
        let candidate = |key| scenic::catalog().iter().position(|item| item.key == key).unwrap();
        let add = candidate("Combine.Add");
        let clamp = candidate("Modify.Value.Clamp");
        session.local_edit(0, 0, 0, add, 2, 0.0, 1).unwrap();
        session.local_edit(0, 0, 0, clamp, 1, 0.0, 1).unwrap();
        session.local_edit(0, 1, 0, clamp, 2, 0.0, 1).unwrap();
        let root = |session: &Session| {
            let project = session.document();
            project.content[&project.fixtures[0].id][0].as_ref().unwrap().root.clone()
        };
        let before = root(&session);
        let selected = session.local_edit(0, 1, 0, clamp, 5, 0.0, 1).unwrap();
        let after = root(&session);
        assert_eq!(after.children.len(), 2);
        assert_eq!(after.children[0].id, before.children[1].id);
        assert_eq!(after.children[1].id, before.children[0].id);
        assert_eq!(after.children[1].children[0].id, before.children[0].children[0].id);
        assert_eq!(selected, 2);
    }

    #[test]
    fn empty_fixture_can_be_repatched_and_started_from_the_native_editor() {
        let mut session = Session::new().unwrap();
        session.add_fixture().unwrap();
        let mut project = session.document().clone();
        project.content.get_mut(&project.fixtures[0].id).unwrap()[0] = None;
        session.replace(session.revision(), project).unwrap();

        assert!(session.local_edit(0, 0, 0, 0, 6, 0.0, 2).is_err());
        assert_eq!(session.label(3, 0, 0, 0, 0), "DMX 1");
        session.local_edit(0, 0, 0, 0, 6, 0.0, 512).unwrap();
        assert_eq!(session.label(3, 0, 0, 0, 0), "DMX 512");
        let audio = schema_session_candidate(1, 0.0);
        let key = scenic::catalog()[audio].key;
        assert!(key.contains(".Audio."));
        assert_eq!(session.local_edit(0, 0, 0, audio, 1, 0.0, 0).unwrap(), 0);
        assert_eq!(session.label(0, 0, 0, 0, audio), format!("1 {}", display_name(key)));
    }

    #[test]
    fn repeated_block_types_keep_independent_properties() {
        let mut session = Session::new().unwrap();
        let clamp = scenic::catalog().iter().position(|item| item.key == "Modify.Value.Clamp").unwrap();
        session.local_edit(0, 0, 0, clamp, 2, 0.0, 1).unwrap();
        session.local_edit(0, 1, 0, clamp, 2, 0.0, 1).unwrap();
        session.local_edit(0, 0, 0, clamp, 0, 0.8, 1).unwrap();
        session.local_edit(0, 1, 0, clamp, 0, 0.25, 1).unwrap();
        assert!(session.label(1, 0, 0, 0, clamp).contains("0.8"));
        assert!(session.label(1, 0, 1, 0, clamp).contains("0.25"));
        assert_eq!(session.label(0, 0, 1, 0, clamp), "2 .Clamp");
        session.local_edit(0, 0, 0, clamp, 6, 0.0, 77).unwrap();
        assert_eq!(session.label(3, 0, 0, 0, clamp), "DMX 77");
    }
}


#[cfg(test)]
mod pocket_tests {
    use super::*;

    #[test]
    fn pocket_mapping_survives_selection_changes_and_pitch_center_preserves_value() {
        let mut session = Session::new().unwrap();
        session.add_fixture().unwrap();
        session.bind_pocket(0, 0, 0, 0).unwrap();
        let mut position = session.pocket_position(0).unwrap();
        session.move_pocket(0, &mut position, 127, false).unwrap();
        assert!(session.pocket_position(0).unwrap() > 0.99);
        session.move_pocket(0, &mut position, 0, true).unwrap();
        assert!(session.pocket_position(0).unwrap() > 0.99);
        session.move_pocket(0, &mut position, 0, false).unwrap();
        assert_eq!(session.pocket_position(0).unwrap(), 0.);
        assert_eq!(properties(stack_rows(&session, 1)[0].node).next().unwrap().value, 0.);
    }
}
