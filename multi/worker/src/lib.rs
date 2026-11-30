use schema_rs::{
    engine::{Command, Engine},
    inputs::{Audio, Event},
    model::{FixtureModel, Project},
    plugins::Registry,
    scenic,
};
use std::{collections::BTreeMap, net::{Ipv4Addr, SocketAddrV4}, sync::{Arc, OnceLock}};

mod bridge;
mod editor;
mod midi;
mod pocket_looks;
mod scene;
mod scene_models;
mod web;

type Result<T> = std::result::Result<T, String>;
const UNIVERSE: u16 = 31001;
const CHANNELS: usize = 512;
const FIXTURE_LIMIT: usize = 8;
const METERS: usize = 9;
const DEFAULT_ARTNET_TARGET: &str = "127.0.0.1:0";
const ARTNET_PORT: u16 = 6454;
const MACRO_NAMES: [&str; 8] = [
    "Macro 1", "Macro 2", "Macro 3", "Macro 4", "Macro 5", "Macro 6", "Macro 7", "Macro 8",
];

const GAIN: &str = "Plugin.mpc.Gain";
const CLOCK: &str = "Plugin.mpc.Clock";
const HOST_LFO: &str = "Plugin.mpc.LFO";
const MACRO: &str = "Plugin.mpc.Macro";
const AUDIO_PEAK: &str = "Plugin.mpc.AudioPeak";
const AUDIO_RMS: &str = "Plugin.mpc.AudioRMS";
const MIDI_CC: &str = "Plugin.mpc.MidiCC";
const MIDI_GATE: &str = "Plugin.mpc.MidiGate";
const MIDI_VELOCITY: &str = "Plugin.mpc.MidiVelocity";
const MIDI_INPUT_CC: &str = "Plugin.mpc.MidiInputCC";
const VELOCITY_NAMES: [&str; 2] = ["Route 1 Velocity", "Route 2 Velocity"];
const CC_NAMES: [&str; 2] = ["Route 1 CC", "Route 2 CC"];
const MIDI_INPUT_NAMES: [&str; 4] = [VELOCITY_NAMES[0], CC_NAMES[0], VELOCITY_NAMES[1], CC_NAMES[1]];
const PEAK_EXPORT_NAMES: [&str; 8] = [
    "Export 1 Peak", "Export 2 Peak", "Export 3 Peak", "Export 4 Peak",
    "Export 5 Peak", "Export 6 Peak", "Export 7 Peak", "Export 8 Peak",
];
const RMS_EXPORT_NAMES: [&str; 8] = [
    "Export 1 RMS", "Export 2 RMS", "Export 3 RMS", "Export 4 RMS",
    "Export 5 RMS", "Export 6 RMS", "Export 7 RMS", "Export 8 RMS",
];
const EXPORT_NAMES: [&str; 8] = [
    "Export 1", "Export 2", "Export 3", "Export 4", "Export 5", "Export 6", "Export 7", "Export 8",
];

fn mpc_components() -> Result<Arc<Registry>> {
    static REGISTRY: OnceLock<Result<Arc<Registry>>> = OnceLock::new();
    REGISTRY.get_or_init(|| Registry::default()
        .load_json("mpc", include_str!("mpc-components.json")).map(Arc::new)).clone()
}

fn mpc_engine(project: Project) -> Result<Engine> {
    Engine::new_with_plugins(project, mpc_components()?)
}

#[derive(Clone, Copy, Default)]
struct ClockInput {
    beats: Option<f64>,
    bpm: Option<f64>,
    playing: bool,
}

struct Session {
    engine: Engine,
    revision: u64,
    driver_scope: Option<editor::DriverScope>,
    marked_branch: Option<(usize, u64, u64)>,
    branch_undo: Option<(usize, u64, u64, schema_rs::model::Stack)>,
    folded_branches: std::collections::BTreeSet<(usize, u64)>,
    beats: f64,
    bpm: f64,
    macros: Option<[f32; MACRO_NAMES.len()]>,
    audio_exports: Option<[[f32; 2]; EXPORT_NAMES.len()]>,
    midi_targets: midi::Targets,
    midi_input: Option<[f32; MIDI_INPUT_NAMES.len()]>,
    macro_clear_undo: Option<(u64, Command)>,
    model_draft: Option<scene_models::ModelDraft>,
    pocket: [Option<editor::PocketTarget>; 12],
    pocket_cursor: Option<(usize, usize, usize)>,
    pocket_looks: pocket_looks::Looks,
}

impl Session {
    fn new() -> Result<Self> {
        let mut project = Project::demo();
        project.name = "Schéma Master".into();
        project.output.enabled = false;
        project.output.universe = UNIVERSE;
        project.output.target = DEFAULT_ARTNET_TARGET.into();
        project.fixtures.truncate(1);
        project.content = BTreeMap::new();
        project.director = vec![None];
        let fixture = &mut project.fixtures[0];
        fixture.name = "Dimmer".into();
        fixture.model = FixtureModel::Dimmer;
        fixture.dmx_model = None;
        fixture.universe = UNIVERSE;
        fixture.address = 1;
        project.content.insert(fixture.id.clone(), vec![Some(Self::default_fixture_stack()?)]);
        Ok(Self { engine: mpc_engine(project)?, revision: 0, driver_scope: None, marked_branch: None, branch_undo: None,
            folded_branches: Default::default(), beats: 0., bpm: 120., macros: None, audio_exports: None,
            midi_targets: midi::Targets::default(), midi_input: None, macro_clear_undo: None, model_draft: None,
            pocket: Default::default(), pocket_cursor: None, pocket_looks: Default::default() })
    }

    fn default_fixture_stack() -> Result<schema_rs::model::Stack> {
        scenic::parse("name: Peak Power\nstack:\n  Create.Value.Audio.PeakPower: {}\n")
    }

    fn document(&self) -> &Project {
        self.engine.project()
    }

    fn revision(&self) -> u64 {
        self.revision
    }

    fn replace(&mut self, expected: u64, project: Project) -> Result<u64> {
        if expected != self.revision() {
            return Err("The graph revision has changed".into());
        }
        let next = self.revision.checked_add(1).ok_or("Revision limit")?;
        self.restore(project)?;
        self.revision = next;
        Ok(next)
    }

    fn restore(&mut self, mut project: Project) -> Result<()> {
        if project.fixtures.is_empty() || project.fixtures.len() > FIXTURE_LIMIT
            || project.fixtures.iter().any(|fixture| fixture.universe != UNIVERSE)
        {
            return Err(format!("Use one to {FIXTURE_LIMIT} fixtures in universe {UNIVERSE}"));
        }
        project.output.enabled = false;
        self.engine = mpc_engine(project)?;
        self.driver_scope = None;
        self.marked_branch = None;
        self.branch_undo = None;
        self.folded_branches.clear();
        self.macros = None;
        self.macro_clear_undo = None;
        self.model_draft = None;
        self.pocket_cursor = None;
        self.audio_exports = None;
        self.midi_targets = midi::Targets::default();
        self.midi_input = None;
        Ok(())
    }

    fn artnet_target(&self) -> u32 {
        self.document().output.target.parse::<SocketAddrV4>().ok()
            .filter(|target| target.port() == ARTNET_PORT)
            .map_or(0, |target| u32::from(*target.ip()))
    }

    fn set_artnet_target(&mut self, address: u32) -> Result<()> {
        let target = if address == 0 {
            DEFAULT_ARTNET_TARGET.to_owned()
        } else {
            SocketAddrV4::new(Ipv4Addr::from(address), ARTNET_PORT).to_string()
        };
        let mut config = self.document().output.clone();
        if config.target == target { return Ok(()); }
        config.target = target;
        self.apply_native(Command::SetOutput { config })
    }

    #[cfg(test)]
    fn tick(&mut self, peak: [f32; METERS], rms: [f32; METERS], dt: f32) -> Result<[u8; CHANNELS]> {
        self.tick_clock(peak, rms, dt, ClockInput::default())
    }

    #[cfg(test)]
    fn tick_clock(&mut self, peak: [f32; METERS], rms: [f32; METERS], dt: f32, clock: ClockInput)
                  -> Result<[u8; CHANNELS]> {
        self.tick_inputs(peak, rms, [0.; MACRO_NAMES.len()], dt, clock)
    }

    fn set_audio_exports(&mut self, values: [[f32; 2]; EXPORT_NAMES.len()]) -> Result<()> {
        let values = values.map(|meters| meters.map(|meter| {
            if (0. ..=1.).contains(&meter) { meter } else { -1. }
        }));
        for (slot, meters) in values.iter().enumerate() {
            if self.audio_exports.is_some_and(|old| old[slot] == *meters) { continue; }
            for (name, value) in [PEAK_EXPORT_NAMES[slot], RMS_EXPORT_NAMES[slot]].into_iter().zip(meters) {
                self.engine.apply(Command::Input {
                    event: Event::Value { name: name.into(), value: f64::from(*value) },
                })?;
            }
        }
        self.audio_exports = Some(values);
        Ok(())
    }

    fn set_midi_inputs(&mut self, values: [f32; MIDI_INPUT_NAMES.len()]) -> Result<()> {
        let values = values.map(|value| if value.is_finite() { value.clamp(0., 1.) } else { 0. });
        for (index, (name, value)) in MIDI_INPUT_NAMES.into_iter().zip(values).enumerate() {
            if self.midi_input.is_some_and(|last| last[index] == value) { continue; }
            self.engine.apply(Command::Input { event: Event::Value { name: name.into(), value: value.into() } })?;
        }
        self.midi_input = Some(values);
        Ok(())
    }

    fn tick_inputs(&mut self, peak: [f32; METERS], rms: [f32; METERS], macros: [f32; MACRO_NAMES.len()],
                   dt: f32, clock: ClockInput) -> Result<[u8; CHANNELS]> {
        if let Some(bpm) = clock.bpm { self.bpm = bpm; }
        self.beats = clock.beats.unwrap_or_else(|| {
            self.beats + if clock.playing { f64::from(dt) * self.bpm / 60. } else { 0. }
        });
        self.engine.apply(Command::Input {
            event: Event::Value { name: "mpc_clock_beats".into(), value: self.beats },
        })?;
        let macros = macros.map(|value| if value.is_finite() { value.clamp(0., 1.) } else { 0. });
        for (index, (name, value)) in MACRO_NAMES.into_iter().zip(macros).enumerate() {
            if self.macros.is_some_and(|last| last[index] == value) {
                continue;
            }
            self.engine.apply(Command::Input {
                event: Event::Value { name: name.into(), value: f64::from(value) },
            })?;
        }
        self.macros = Some(macros);
        for (slot, (peak, level)) in peak.into_iter().zip(rms).enumerate() {
            self.engine.apply(Command::Input {
                event: Event::Audio {
                    slot,
                    audio: Audio {
                        peak: f64::from(peak.clamp(0.0, 1.0)),
                        level: f64::from(level.clamp(0.0, 1.0)),
                        ..Audio::default()
                    },
                },
            })?;
        }
        self.engine.tick(f64::from(dt));
        let snapshot = self.engine.snapshot();
        self.midi_targets = midi::collect(self.document(), &snapshot.fixtures);
        if let Some(error) = snapshot.diagnostics.first() {
            return Err(error.clone());
        }
        let mut frame = [0; CHANNELS];
        if let Some(channels) = snapshot.universes.get(&UNIVERSE) {
            let length = channels.len().min(CHANNELS);
            frame[..length].copy_from_slice(&channels[..length]);
        }
        Ok(frame)
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn two_tap_fixture_project() -> Project {
        let mut session = Session::new().unwrap();
        session.add_fixture().unwrap();
        let mut project = session.document().clone();
        for (index, fixture) in project.fixtures.iter().enumerate() {
            let stack = project.content.get_mut(&fixture.id).unwrap()[0].as_mut().unwrap();
            stack.root.properties.insert("Slot".into(), serde_json::json!(index + 1));
        }
        project
    }

    #[test]
    fn fresh_session_routes_its_own_peak_to_one_dimmer_on_dmx_one() {
        let mut session = Session::new().unwrap();
        let project = session.document();
        assert_eq!(project.fixtures.len(), 1);
        let fixture = &project.fixtures[0];
        assert_eq!(fixture.model, FixtureModel::Dimmer);
        assert_eq!(fixture.address, 1);
        assert_eq!(project.footprint(fixture).unwrap(), 1);
        let stack = project.content[&fixture.id][0].as_ref().unwrap();
        assert_eq!(stack.root.behavior, "Create.Value.Audio.PeakPower");
        assert_eq!(stack.root.properties["Slot"], 0);
        let frame = session.tick(meters([0.5, 0.2, 1.]), [0.; METERS], 0.03).unwrap();
        assert_eq!(&frame[..2], &[128, 0]);
    }

    #[test]
    fn graph_audio_exports_are_independent_and_distinguish_silence_from_stale() {
        let mut session = Session::new().unwrap();
        let mut project = two_tap_fixture_project();
        for (index, name) in ["AudioPeak", "AudioRMS"].into_iter().enumerate() {
            let id = project.fixtures[index].id.clone();
            let source = [PEAK_EXPORT_NAMES[1], RMS_EXPORT_NAMES[1]][index];
            project.content.get_mut(&id).unwrap()[0] = Some(scenic::with_plugins(mpc_components().unwrap(), || {
                scenic::parse(&format!("name: Test\nstack:\n  Plugin.mpc.{name}: {{Export: '{source}', Fallback: 0.25}}\n"))
            }).unwrap());
        }
        session.replace(0, project).unwrap();
        let silence = [0.; METERS];
        let mut exports = [[-1.; 2]; EXPORT_NAMES.len()];
        exports[1] = [0.8, 0.4];
        session.set_audio_exports(exports).unwrap();
        let output = session.tick(silence, silence, 0.03).unwrap();
        assert_eq!(&output[..2], &[204, 102]);
        exports[1] = [0., 0.];
        session.set_audio_exports(exports).unwrap();
        let output = session.tick(silence, silence, 0.03).unwrap();
        assert_eq!(&output[..2], &[0, 0]);
        exports[1] = [-1., -1.];
        session.set_audio_exports(exports).unwrap();
        let output = session.tick(silence, silence, 0.03).unwrap();
        assert_eq!(&output[..2], &[64, 64]);
    }

    fn meters(first: [f32; 3]) -> [f32; METERS] {
        let mut result = [0.0; METERS];
        result[..3].copy_from_slice(&first);
        result
    }

    fn render_test_stack(stack: &str, peaks: &[f32], dt: f32) -> Vec<[u8; CHANNELS]> {
        let mut session = Session::new().unwrap();
        let mut project = session.document().clone();
        let fixture = &mut project.fixtures[0];
        fixture.address = 10;
        fixture.model = FixtureModel::Rgb;
        fixture.pixel_positions.resize(2, [0.; 3]);
        project.content.get_mut(&fixture.id).unwrap()[0] = Some(scenic::parse(stack).unwrap());
        session.replace(0, project).unwrap();
        peaks.iter().map(|&peak| session.tick(meters([0., peak, 0.]), [0.; METERS], dt).unwrap()).collect()
    }

    #[test]
    fn multiplies_color_by_grayscale_or_scalar_on_every_rgb_pixel() {
        let color = "      - Create.Color.Color: {Color: '#80FF40'}\n";
        for modulation in [
            "      - Convert.Value.ToColor:\n          in:\n            - Create.Value.Constant: {Value: 0.25}\n",
            "      - Create.Value.Constant: {Value: 0.25}\n",
        ] {
            for (first, second) in [(color, modulation), (modulation, color)] {
                let stack = format!("name: Multiply\nstack:\n  Combine.Multiply:\n    in:\n{first}{second}");
                let output = render_test_stack(&stack, &[0.], 0.03);
                assert_eq!(&output[0][9..15], &[32, 64, 16, 32, 64, 16]);
            }
        }
    }

    #[test]
    fn color_option_dims_rgb_by_incoming_value_and_defaults_to_full_color() {
        let dim = "name: Color\nstack:\n  Create.Color.Color:\n    Color: '#80FF40'\n    Dim by incoming value: true\n    in:\n      - Create.Value.Constant: {Value: 0.25}\n";
        let output = render_test_stack(dim, &[0.], 0.03);
        assert_eq!(&output[0][9..15], &[32, 64, 16, 32, 64, 16]);
        let output = render_test_stack(&dim.replace("    Dim by incoming value: true\n", ""), &[0.], 0.03);
        assert_eq!(&output[0][9..15], &[128, 255, 64, 128, 255, 64]);
        let output = render_test_stack("name: Color\nstack:\n  Create.Color.Color: {Color: '#80FF40', Dim by incoming value: true}\n", &[0.], 0.03);
        assert_eq!(&output[0][9..15], &[128, 255, 64, 128, 255, 64]);
    }

    #[test]
    fn running_map_normalizes_recent_input_range() {
        let stack = "name: Running map\nstack:\n  Modify.Value.RunningMap:\n    Duration: 0.5\n    Filter Time: 0\n    in:\n      - Create.Value.Audio.PeakPower: {Slot: 1}\n";
        let output = render_test_stack(stack, &[0.25, 0.75, 0.5, 0.5, 0.5, 0.5, 0.5], 0.2);
        let levels: Vec<_> = output.iter().map(|frame| frame[9]).collect();
        assert_eq!(levels, [0, 255, 128, 0, 0, 0, 0]);
    }

    #[test]
    fn rgb_pixels_render_their_full_footprint_and_reject_overlap() {
        let mut session = Session::new().unwrap();
        let mut project = two_tap_fixture_project();
        project.fixtures[1].address = 7;
        project.fixtures[0].model = FixtureModel::Rgb;
        project.fixtures[0].pixel_positions.resize(2, [0.; 3]);
        session.replace(0, project.clone()).unwrap();
        let output = session.tick(meters([0., 0.5, 0.25]), [0.; METERS], 0.03).unwrap();
        assert_eq!(&output[..7], &[128, 128, 128, 128, 128, 128, 64]);
        project.fixtures[1].address = 6;
        assert!(session.replace(1, project).is_err());
        assert_eq!(session.document().fixtures[1].address, 7);
    }

    #[test]
    fn renders_two_distinct_addresses_and_rejects_overlap() {
        let mut session = Session::new().unwrap();
        let mut document = two_tap_fixture_project();
        document.fixtures[0].address = 17;
        document.fixtures[1].address = 101;
        session.replace(0, document.clone()).unwrap();
        let frame = session.tick(meters([0.0, 0.2, 0.6]), meters([0.0, 0.1, 0.5]), 1.0 / 30.0).unwrap();
        assert_eq!(frame[16], 51);
        assert_eq!(frame[100], 153);
        document.fixtures[1].address = 17;
        assert!(session.replace(1, document.clone()).is_err());
        assert!(session.replace(0, document).is_err());
        assert_eq!(session.revision(), 1);
        assert_eq!(session.document().fixtures[1].address, 101);
    }

    #[test]
    fn two_taps_can_share_one_fixture_with_an_explicit_merge() {
        let mut session = Session::new().unwrap();
        let mut project = session.document().clone();
        let graph = scenic::parse(
            "name: Merge\nstack:\n  Combine.Add:\n    in:\n      - Create.Value.Audio.PeakPower:\n          Slot: 1\n      - Create.Value.Audio.PeakPower:\n          Slot: 2\n",
        ).unwrap();
        project.content.insert(project.fixtures[0].id.clone(), vec![Some(graph)]);
        session.replace(0, project).unwrap();
        let frame = session.tick(meters([0.0, 0.2, 0.6]), [0.0; METERS], 0.033).unwrap();
        assert_eq!(frame[0], 204);
        assert_eq!(frame[1], 0);
        let frame = session.tick(meters([0.0, 0.2, 0.0]), [0.0; METERS], 0.033).unwrap();
        assert_eq!(frame[0], 51);
    }

    #[test]
    fn graph_can_read_the_eighth_tap() {
        let mut session = Session::new().unwrap();
        let mut project = session.document().clone();
        let layer = project.content.get_mut(&project.fixtures[0].id).unwrap()[0].as_mut().unwrap();
        layer.root.properties.insert("Slot".into(), serde_json::json!(8));
        session.replace(0, project).unwrap();
        let mut peak = [0.0; METERS];
        peak[8] = 0.4;
        assert_eq!(session.tick(peak, [0.0; METERS], 0.033).unwrap()[0], 102);
    }
}
