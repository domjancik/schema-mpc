use crate::{bridge::Handle, Result, Session, CHANNELS, FIXTURE_LIMIT, UNIVERSE};
use schema_rs::{engine::Command, model::{Fixture, FixtureModel}, scenic};

pub(crate) const COLUMNS: usize = 9;
pub(crate) const ROWS: usize = 5;

fn model_index(fixture: &Fixture) -> u16 {
    if fixture.dmx_model.is_some() { return 3; }
    match fixture.model { FixtureModel::Dimmer => 0, FixtureModel::Rgb => 1, FixtureModel::Rgbw => 2 }
}

fn scene_cell(position: [f64; 3]) -> (usize, usize) {
    let x = (position[0] + 4.).round().clamp(0., (COLUMNS - 1) as f64);
    let y = (position[2] + 2.).round().clamp(0., (ROWS - 1) as f64);
    (x as usize, y as usize)
}

impl Session {
    pub(crate) fn add_fixture(&mut self) -> Result<usize> {
        let project = self.document();
        let index = project.fixtures.len();
        if index >= FIXTURE_LIMIT {
            return Err("Fixture limit reached".into());
        }
        let mut occupied = [false; CHANNELS];
        for fixture in &project.fixtures {
            let start = usize::from(fixture.address) - 1;
            occupied[start..start + project.footprint(fixture)?].fill(true);
        }
        let address = occupied.iter().position(|&used| !used).ok_or("Universe is full")? + 1;
        let number = (1..).find(|n| {
            let id = format!("mpc-fixture-{n}");
            !project.fixtures.iter().any(|fixture| fixture.id == id)
        }).ok_or("No fixture ID available")?;
        let id = format!("mpc-fixture-{number}");
        let cell = (0..COLUMNS * ROWS).find(|&cell| {
            !project.fixtures.iter().any(|fixture| {
                scene_cell(fixture.position) == (cell % COLUMNS, cell / COLUMNS)
            })
        }).unwrap_or(0);
        let fixture = Fixture {
            id: id.clone(), name: format!("Fixture {}", index + 1),
            marker_color: None, dmx_model: None, setup_channel: 0, rotation: [0.; 3],
            pixel_positions: vec![[0.; 3]], pixel_reverse: false, groups: Vec::new(),
            position: [(cell % COLUMNS) as f64 - 4., 0., (cell / COLUMNS) as f64 - 2.],
            model: FixtureModel::Dimmer, universe: UNIVERSE, address: address as u16, dimmer: 1.,
        };
        let stack = scenic::parse(&format!(
            "name: Tap {slot}\nstack:\n  Create.Value.Audio.PeakPower:\n    Slot: {slot}\n",
            slot = index + 1,
        ))?;
        self.apply_native(Command::Batch { commands: vec![
            Command::AddFixture { fixture },
            Command::ReplaceLayer { fixture: id, layer: 0, stack: Some(stack) },
        ]})?;
        Ok(index)
    }

    pub(crate) fn set_scene_position(&mut self, index: usize, x: usize, y: usize) -> Result<()> {
        if x >= COLUMNS || y >= ROWS { return Err("Outside the stage grid".into()); }
        let fixture = self.document().fixtures.get(index).ok_or("Choose a fixture")?;
        let mut position = fixture.position;
        (position[0], position[2]) = (x as f64 - 4., y as f64 - 2.);
        if position == fixture.position { return Ok(()); }
        self.apply_native(Command::MoveFixture { fixture: fixture.id.clone(), position })
    }
}

// These fields are copied as one inventory so Patch and Scene agree on a fixture's identity.
#[repr(C)]
pub struct SceneFixture {
    key: u64,
    address: u16,
    width: u16,
    model: u16,
    pixels: u16,
    x: u8,
    y: u8,
    name: [u8; 46],
}

#[no_mangle]
pub unsafe extern "C" fn schema_session_scene_inventory(
    handle: *const Handle, rows: *mut [SceneFixture; FIXTURE_LIMIT], revision: *mut u64,
) -> usize {
    let (Some(handle), Some(rows), Some(revision)) = (handle.as_ref(), rows.as_mut(), revision.as_mut())
        else { return 0 };
    handle.shared.with_session(|session| {
        let project = session.document();
        *revision = session.revision();
        for (fixture, row) in project.fixtures.iter().zip(rows.iter_mut()) {
            let (x, y) = scene_cell(fixture.position);
            let key = fixture.id.bytes().fold(0xcbf29ce484222325u64,
                |hash, byte| (hash ^ u64::from(byte)).wrapping_mul(0x100000001b3));
            let mut name = [0; 46];
            let length = fixture.name.char_indices().map(|(i, ch)| i + ch.len_utf8())
                .take_while(|&end| end < name.len()).last().unwrap_or(0);
            name[..length].copy_from_slice(&fixture.name.as_bytes()[..length]);
            *row = SceneFixture {
                key, address: fixture.address, width: project.footprint(fixture).unwrap_or(0) as u16,
                model: model_index(fixture), pixels: fixture.pixel_positions.len() as u16,
                x: x as u8, y: y as u8, name,
            };
        }
        project.fixtures.len()
    })
}

#[no_mangle]
pub unsafe extern "C" fn schema_session_scene_add(handle: *const Handle, revision: u64) -> i32 {
    let Some(handle) = handle.as_ref() else { return -1 };
    handle.shared.with_session(|session| {
        if session.revision() != revision { return -6; }
        session.add_fixture().map(|index| index as i32).unwrap_or(-7)
    })
}

#[no_mangle]
pub unsafe extern "C" fn schema_session_scene_place(
    handle: *const Handle, index: usize, x: usize, y: usize, revision: u64,
) -> bool {
    handle.as_ref().is_some_and(|handle| handle.shared.with_session(|session| {
        session.revision() == revision && session.set_scene_position(index, x, y).is_ok()
    }))
}
