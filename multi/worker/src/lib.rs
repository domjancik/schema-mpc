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
mod web;

type Result<T> = std::result::Result<T, String>;
const UNIVERSE: u16 = 31001;
const CHANNELS: usize = 512;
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
    marked_branch: Option<(usize, u64, u64)>,
    beats: f64,
    bpm: f64,
    macros: Option<[f32; MACRO_NAMES.len()]>,
    macro_clear_undo: Option<(u64, Command)>,
}

impl Session {
    fn new() -> Result<Self> {
        let mut project = Project::demo();
        project.name = "Schéma Master".into();
        project.output.enabled = false;
        project.output.universe = UNIVERSE;
        project.output.target = DEFAULT_ARTNET_TARGET.into();
        project.fixtures.truncate(2);
        project.content = BTreeMap::new();
        project.director = vec![None];
        for (index, fixture) in project.fixtures.iter_mut().enumerate() {
            let slot = index + 1;
            fixture.name = format!("Tap {slot} dimmer");
            fixture.model = FixtureModel::Dimmer;
            fixture.dmx_model = None;
            fixture.universe = UNIVERSE;
            fixture.address = slot as u16;
            let stack = scenic::parse(&format!(
                "name: Tap {slot}\nstack:\n  Create.Value.Audio.PeakPower:\n    Slot: {slot}\n"
            ))?;
            project.content.insert(fixture.id.clone(), vec![Some(stack)]);
        }
        Ok(Self { engine: mpc_engine(project)?, revision: 0, marked_branch: None, beats: 0., bpm: 120., macros: None, macro_clear_undo: None })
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
        if project.fixtures.is_empty() || project.fixtures.len() > 2
            || project.fixtures.iter().any(|fixture| fixture.universe != UNIVERSE)
        {
            return Err("Use one or two fixtures in universe 31001".into());
        }
        project.output.enabled = false;
        self.engine = mpc_engine(project)?;
        self.macros = None;
        self.macro_clear_undo = None;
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
        let mut project = session.document().clone();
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
        let mut document = session.document().clone();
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
        let removed = project.fixtures.pop().unwrap();
        project.content.remove(&removed.id);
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
