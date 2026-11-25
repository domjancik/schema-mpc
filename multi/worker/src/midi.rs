use crate::{bridge::Handle, MIDI_CC, MIDI_GATE};
use schema_rs::model::{FixtureSnapshot, Node, Project};
use schema_rs::scenic;

const CAPACITY: usize = 8;

#[derive(Clone, Copy, Default)]
#[repr(C)]
pub(crate) struct Target {
    node: u64,
    fixture_layer: u32,
    kind: u32,
    channel: u32,
    number: u32,
    level: f32,
    start: f32,
    end: f32,
    response: f32,
}

pub(crate) type Targets = [Target; CAPACITY];

fn scan(node: &Node, frame: &FixtureSnapshot, fixture: usize, layer: usize, targets: &mut Targets) {
    if targets.iter().all(|target| target.kind != 0) { return; }
    let kind = match node.behavior.as_str() {
        MIDI_CC => 1,
        MIDI_GATE => 2,
        _ => 0,
    };
    if kind != 0 && !node.bypassed {
        let value = frame.nodes.get(&format!("{layer}/{}", node.id)).and_then(|bank| bank.value);
        if let Some(value) = value.filter(|value| value.is_finite()) {
            let number = |name: &str, default: f64, min: f64, max: f64| {
                node.properties.get(name).and_then(scenic::number).unwrap_or(default).clamp(min, max) as f32
            };
            let channel = number("Channel", 3., 1., 16.) as u32 - 1;
            let note_or_cc = if kind == 1 { number("CC", 74., 0., 119.) }
                             else { number("Note", 60., 0., 127.) } as u32;
            let entry = Target {
                node: node.id,
                fixture_layer: ((fixture << 8) | layer) as u32,
                kind, channel, number: note_or_cc,
                level: value.clamp(0., 1.) as f32,
                start: if kind == 1 { number("CC Low", 0., 0., 127.) } else { number("Threshold", 0.5, 0.01, 1.) },
                end: if kind == 1 { number("CC High", 127., 0., 127.) }
                     else { number("Hysteresis", 0.1, 0., 1.) },
                response: if kind == 1 { number("Smoothing", 40., 0., 500.) }
                          else { number("Velocity", 100., 1., 127.) },
            };
            let duplicate = targets.iter().any(|target| {
                target.kind == kind && target.channel == channel && target.number == note_or_cc
            });
            if !duplicate {
                if let Some(slot) = targets.iter_mut().find(|target| target.kind == 0) {
                    *slot = entry;
                }
            }
        }
    }
    for child in &node.children { scan(child, frame, fixture, layer, targets); }
}

pub(crate) fn collect(project: &Project, frames: &[FixtureSnapshot]) -> Targets {
    let mut targets = Targets::default();
    for (fixture, frame) in frames.iter().enumerate() {
        for (layer, stack) in project.content.get(&frame.fixture.id).into_iter().flatten().enumerate() {
            if let Some(stack) = stack.as_ref().filter(|stack| stack.enabled) {
                scan(&stack.root, frame, fixture, layer, &mut targets);
            }
        }
    }
    targets
}

#[no_mangle]
pub unsafe extern "C" fn schema_session_midi_targets(handle: *const Handle, out: *mut Targets) {
    if let (Some(handle), Some(out)) = (handle.as_ref(), out.as_mut()) {
        *out = handle.shared.with_session(|session| session.midi_targets);
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::{mpc_components, Session, METERS};

    #[test]
    fn midi_targets_take_the_real_pre_output_graph_values_and_ignore_bypass() {
        let mut session = Session::new().unwrap();
        let mut project = session.document().clone();
        let id = project.fixtures[0].id.clone();
        project.content.get_mut(&id).unwrap()[0] = Some(scenic::with_plugins(mpc_components().unwrap(), || {
            scenic::parse("name: MIDI test\nstack:\n  Plugin.mpc.MidiCC:\n    Channel: 3\n    CC: 74\n    in:\n      - Create.Value.Audio.PeakPower: {Slot: 1}\n")
        }).unwrap());
        session.replace(0, project).unwrap();
        let mut peak = [0.; METERS];
        peak[1] = 0.6;
        session.tick(peak, [0.; METERS], 0.03).unwrap();
        let target = session.midi_targets[0];
        assert_eq!((target.kind, target.channel, target.number), (1, 2, 74));
        assert!((target.level - 0.6).abs() < 0.0001);
        let mut disabled = session.document().clone();
        disabled.content.get_mut(&id).unwrap()[0].as_mut().unwrap().root.bypassed = true;
        session.replace(1, disabled).unwrap();
        session.tick(peak, [0.; METERS], 0.03).unwrap();
        assert!(session.midi_targets.iter().all(|target| target.kind == 0));
    }
}
