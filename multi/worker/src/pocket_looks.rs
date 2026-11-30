use crate::{bridge::{Handle, MAX_STATE}, editor::PocketTarget, Command, Project, Result, Session};
use schema_rs::model::ContentEntry;
use serde::{Deserialize, Serialize};

const SLOTS: usize = 9;
const CAPTURE_RESERVE: usize = 32 * 1024;

#[derive(Clone, Debug, Serialize, Deserialize)]
struct Slot {
    preset: bool,
    entries: Vec<ContentEntry>,
}

#[derive(Default)]
pub(crate) struct Looks {
    slots: [Option<Slot>; SLOTS],
    undo: Option<(u64, Vec<ContentEntry>)>,
    last: Option<usize>,
    author_undo: Option<(u64, ContentEntry)>,
}

#[derive(Serialize)]
struct Stored<'a> {
    #[serde(flatten)]
    project: &'a Project,
    pocket_looks: &'a [Option<Slot>; SLOTS],
    pocket_bindings: &'a [Option<PocketTarget>; 12],
}

struct Extension {
    pocket_looks: [Option<Slot>; SLOTS],
    pocket_bindings: [Option<PocketTarget>; 12],
}

impl Looks {
    pub(crate) fn decode(bytes: &[u8], session: &mut Session, legacy: bool) -> Result<()> {
        let mut project: serde_json::Value = serde_json::from_slice(bytes).map_err(|error| error.to_string())?;
        let map = project.as_object_mut().ok_or("Invalid Session state")?;
        let stored = Extension {
            pocket_looks: map.remove("pocket_looks").map(serde_json::from_value).transpose()
                .map_err(|error| error.to_string())?.unwrap_or_default(),
            pocket_bindings: map.remove("pocket_bindings").map(serde_json::from_value).transpose()
                .map_err(|error| error.to_string())?.unwrap_or_default(),
        };
        let mut project: Project = serde_json::from_value(project).map_err(|error| error.to_string())?;
        if legacy { project.output.target = crate::DEFAULT_ARTNET_TARGET.into(); }
        session.restore(project)?;
        session.pocket = stored.pocket_bindings;
        session.pocket_looks.slots = stored.pocket_looks;
        Ok(())
    }

    pub(crate) fn encode(&self, project: &Project, bindings: &[Option<PocketTarget>; 12]) -> Result<Vec<u8>> {
        if self.slots.iter().all(Option::is_none) && bindings.iter().all(Option::is_none) {
            return serde_json::to_vec(project).map_err(|error| error.to_string());
        }
        serde_json::to_vec(&Stored {project, pocket_looks: &self.slots, pocket_bindings: bindings})
            .map_err(|error| error.to_string())
    }
}

fn target(project: &Project, fixture: usize) -> Result<ContentEntry> {
    let id = &project.fixtures.get(fixture).ok_or("Choose a fixture")?.id;
    Ok(ContentEntry { fixture: id.clone(), layer: 0,
        stack: project.content.get(id).and_then(|layers| layers.first()).cloned().flatten() })
}

impl Session {
    fn capture_pocket_look(&mut self, slot: usize, fixture: usize, targets: u8, preset: bool) -> Result<()> {
        let project = self.document();
        let entries = if preset {
            let source = target(project, fixture)?.stack.ok_or("The source stack is empty")?;
            (0..project.fixtures.len()).filter(|&index| targets & (1 << index) != 0)
                .map(|index| {
                    let mut entry = target(project, index)?;
                    entry.stack = Some(source.clone());
                    Ok(entry)
                }).collect::<Result<Vec<_>>>()?
        } else {
            (0..project.fixtures.len()).filter(|&index| targets & (1 << index) != 0)
                .map(|index| target(project, index)).collect::<Result<Vec<_>>>()?
        };
        if entries.is_empty() { return Err("Choose at least one fixture".into()); }
        let old_slot = self.pocket_looks.slots[slot].replace(Slot { preset, entries });
        if !self.pocket_looks.encode(self.document(), &self.pocket)
            .is_ok_and(|bytes| bytes.len() <= MAX_STATE - CAPTURE_RESERVE) {
            self.pocket_looks.slots[slot] = old_slot;
            return Err("There is no room to save this slot".into());
        }
        self.pocket_looks.last = None;
        Ok(())
    }

    fn recall_pocket_look(&mut self, slot: usize) -> Result<()> {
        let entries = self.pocket_looks.slots[slot].as_ref().ok_or("This slot is empty")?.entries.clone();
        let project = self.document();
        let before = entries.iter().map(|entry| {
            let fixture = project.fixtures.iter().position(|fixture| fixture.id == entry.fixture)
                .ok_or("A saved fixture is missing")?;
            target(project, fixture)
        }).collect::<Result<Vec<_>>>()?;
        self.apply_native(Command::ApplyContent { entries })?;
        self.pocket_looks.undo = Some((self.revision(), before));
        self.pocket_looks.last = Some(slot);
        Ok(())
    }

    fn undo_pocket_look(&mut self) -> Result<()> {
        let (revision, entries) = self.pocket_looks.undo.as_ref().ok_or("No recall to undo")?;
        if *revision != self.revision() { return Err("The stack changed after recall".into()); }
        self.apply_native(Command::ApplyContent { entries: entries.clone() })?;
        self.pocket_looks.undo = None;
        self.pocket_looks.last = None;
        Ok(())
    }
}

#[no_mangle]
pub unsafe extern "C" fn schema_session_pocket_look(
    handle: *const Handle, action: u32, slot: usize, fixture: usize, targets: u8,
) -> u32 {
    let Some(handle) = handle.as_ref() else { return 0 };
    if slot >= SLOTS { return 0; }
    handle.shared.with_session(|session| match action {
        0 => session.pocket_looks.slots[slot].as_ref().map_or(0, |entry|
            1 + u32::from(entry.preset) + 2 * u32::from(session.pocket_looks.last == Some(slot))),
        1 | 2 => u32::from(session.capture_pocket_look(slot, fixture, targets, action == 2).is_ok()),
        3 => u32::from(session.recall_pocket_look(slot).is_ok()),
        4 => u32::from(session.undo_pocket_look().is_ok()),
        5 => {
            session.pocket_looks.slots[slot] = None;
            if session.pocket_looks.last == Some(slot) { session.pocket_looks.last = None; }
            1
        }
        6 => {
            let Ok(entry) = target(session.document(), fixture) else { return 0; };
            session.pocket_looks.author_undo = session.revision().checked_add(1).map(|rev| (rev, entry));
            1
        }
        7 => {
            let Some((revision, entry)) = session.pocket_looks.author_undo.as_ref() else { return 0; };
            if *revision != session.revision() { return 0; }
            let command = Command::ApplyContent { entries: vec![entry.clone()] };
            if session.apply_native(command).is_err() { return 0; }
            session.pocket_looks.author_undo = None;
            1
        }
        8 => u32::from(session.pocket_looks.author_undo.as_ref().is_some_and(|(rev, _)| *rev == session.revision())),
        _ => 0,
    })
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn preset_applies_to_both_fixtures_and_undo_is_revision_guarded() {
        let mut session = Session::new().unwrap();
        session.add_fixture().unwrap();
        let second = session.document().fixtures[1].id.clone();
        let node = session.document().content[&second][0].as_ref().unwrap().root.id;
        session.apply_native(Command::SetProperty {
            fixture: second, layer: 0, node, key: "Slot".into(), value: 2.into(),
        }).unwrap();
        let original = session.document().clone();
        session.capture_pocket_look(0, 0, 3, true).unwrap();
        let serialized = session.pocket_looks.encode(session.document(), &session.pocket).unwrap();
        let mut restored = Session::new().unwrap();
        Looks::decode(&serialized, &mut restored, false).unwrap();
        session = restored;
        assert_eq!(*session.document(), original);
        session.recall_pocket_look(0).unwrap();
        assert_eq!(target(session.document(), 0).unwrap().stack, target(session.document(), 1).unwrap().stack);
        assert_eq!(session.revision(), 1);
        session.undo_pocket_look().unwrap();
        assert_eq!(*session.document(), original);
        session.recall_pocket_look(0).unwrap();
        session.revision += 1;
        assert!(session.undo_pocket_look().is_err());
    }
}
