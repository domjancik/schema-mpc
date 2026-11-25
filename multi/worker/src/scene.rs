use crate::{bridge::Handle, Result, Session, CHANNELS, FIXTURE_LIMIT, UNIVERSE};
use schema_rs::{engine::Command, model::{Fixture, FixtureModel, Project}, scenic};

pub(crate) const COLUMNS: usize = 9;
pub(crate) const ROWS: usize = 5;

pub(crate) const MODEL_LIMIT: usize = 3 + 128;

pub(crate) fn model_index(project: &Project, fixture: &Fixture) -> u16 {
    if let Some(id) = fixture.dmx_model.as_ref() {
        if let Some(index) = project.dmx_models.keys().position(|key| key == id) {
            return 3 + index as u16;
        }
    }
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

    fn remove_fixture(&mut self, index: usize, revision: u64) -> Result<usize> {
        if self.revision() != revision { return Err("The graph revision has changed".into()); }
        let project = self.document();
        if project.fixtures.len() <= 1 { return Err("Keep at least one fixture".into()); }
        let fixture = project.fixtures.get(index).ok_or("Choose a fixture")?.id.clone();
        let next = index.min(project.fixtures.len() - 2);
        let folded = self.folded_branches.iter().filter_map(|&(fixture, node)| {
            (fixture != index).then(|| (fixture - usize::from(fixture > index), node))
        }).collect();
        self.apply_native(Command::RemoveFixture { fixture })?;
        self.folded_branches = folded;
        self.marked_branch = None;
        self.branch_undo = None;
        Ok(next)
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

#[repr(C)]
pub struct SceneModel {
    width: u16,
    name: [u8; 62],
}

fn copy_label<const N: usize>(text: &str) -> [u8; N] {
    let mut label = [0; N];
    let mut length = text.len().min(N - 1);
    while !text.is_char_boundary(length) { length -= 1; }
    label[..length].copy_from_slice(&text.as_bytes()[..length]);
    label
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
    models: *mut [SceneModel; MODEL_LIMIT], model_count: *mut usize,
) -> usize {
    let (Some(handle), Some(rows), Some(revision)) = (handle.as_ref(), rows.as_mut(), revision.as_mut())
        else { return 0 };
    handle.shared.with_session(|session| {
        let project = session.document();
        *revision = session.revision();
        if let (Some(models), Some(model_count)) = (models.as_mut(), model_count.as_mut()) {
            for (index, (name, width)) in [("Dimmer", 1), ("RGB", 3), ("RGBW", 4)].into_iter().enumerate() {
                models[index] = SceneModel { width, name: copy_label(name) };
            }
            for (entry, model) in models[3..].iter_mut().zip(project.dmx_models.values()) {
                *entry = SceneModel { width: model.slots.len() as u16, name: copy_label(&model.name) };
            }
            *model_count = 3 + project.dmx_models.len();
        }
        for (fixture, row) in project.fixtures.iter().zip(rows.iter_mut()) {
            let (x, y) = scene_cell(fixture.position);
            let key = fixture.id.bytes().fold(0xcbf29ce484222325u64,
                |hash, byte| (hash ^ u64::from(byte)).wrapping_mul(0x100000001b3));
            *row = SceneFixture {
                key, address: fixture.address, width: project.footprint(fixture).unwrap_or(0) as u16,
                model: model_index(project, fixture), pixels: fixture.pixel_positions.len() as u16,
                x: x as u8, y: y as u8, name: copy_label(&fixture.name),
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
pub unsafe extern "C" fn schema_session_scene_remove(handle: *const Handle, index: usize, revision: u64) -> i32 {
    let Some(handle) = handle.as_ref() else { return -1 };
    handle.shared.with_session(|session| {
        if session.revision() != revision { return -6; }
        session.remove_fixture(index, revision).map(|index| index as i32).unwrap_or(-8)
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

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn model_edit_preserves_patched_graph_and_rejects_invalid_growth() {
        let mut session = Session::new().unwrap();
        let (_, mut model) = crate::scene_models::copy_model(session.document(), 1).unwrap();
        assert_eq!(model.slots.len(), 3);
        session.apply_native(Command::UpsertDmxModel { id: "test-model".into(), model: model.clone() }).unwrap();
        let mut fixture = session.document().fixtures[0].clone();
        fixture.address = 510;
        fixture.dmx_model = Some("test-model".into());
        session.apply_native(Command::SetFixture { fixture }).unwrap();
        let saved = session.document().clone();
        model.slots.push(model.slots[0].clone());
        assert!(session.apply_native(Command::UpsertDmxModel { id: "test-model".into(), model }).is_err());
        assert_eq!(session.document(), &saved);
    }

    #[test]
    fn remove_fixture_keeps_other_graphs_and_rejects_stale_or_final_delete() {
        let mut session = Session::new().unwrap();
        session.add_fixture().unwrap();
        let before = session.document().clone();
        let revision = session.revision();
        assert!(session.remove_fixture(1, revision - 1).is_err());
        assert_eq!(session.document().fixtures.len(), 3);
        assert_eq!(session.remove_fixture(1, revision).unwrap(), 1);
        assert_eq!(session.document().fixtures[1].id, before.fixtures[2].id);
        assert!(!session.document().content.contains_key(&before.fixtures[1].id));
        for index in [0, 2] {
            let id = &before.fixtures[index].id;
            assert_eq!(session.document().content[id], before.content[id]);
        }
        assert_eq!(session.remove_fixture(1, session.revision()).unwrap(), 0);
        assert!(session.remove_fixture(0, session.revision()).is_err());
        assert_eq!(session.document().fixtures.len(), 1);
    }
}
