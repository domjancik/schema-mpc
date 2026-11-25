
use crate::{bridge::Handle, Result, Session, CHANNELS};
use schema_rs::{
    engine::Command,
    model::Project,
    output_design::{ModelDefinition, Slot, Source},
};

const SOURCES: [Source; 12] = [
    Source::Value, Source::Lightness, Source::Red, Source::Green, Source::Blue, Source::White,
    Source::Pan, Source::Tilt, Source::Speed, Source::Duration, Source::Constant, Source::Channel,
];
const LABELS: [&str; 12] = [
    "Dimmer", "Lightness", "Red", "Green", "Blue", "White", "Pan", "Tilt", "Speed", "Duration",
    "Constant", "Named channel",
];

fn blank_slot(source: usize) -> Slot {
    Slot {
        name: LABELS[source].into(), source: SOURCES[source], constant: 0, channel: String::new(),
        minimum: 0, maximum: 255, fine: false,
    }
}

pub(crate) fn copy_model(project: &Project, model: usize) -> Result<(Option<String>, ModelDefinition)> {
    if model >= 3 {
        let (id, definition) = project.dmx_models.iter().nth(model - 3).ok_or("Model missing")?;
        return Ok((Some(id.clone()), definition.clone()));
    }
    let (name, slots): (_, &[usize]) = match model {
        0 => ("Dimmer", &[0]),
        1 => ("RGB", &[2, 3, 4]),
        _ => ("RGBW", &[2, 3, 4, 5]),
    };
    Ok((None, ModelDefinition { name: name.into(), slots: slots.iter().copied().map(blank_slot).collect() }))
}

pub(crate) struct ModelDraft {
    id: String,
    model: ModelDefinition,
    revision: u64,
}

impl Session {
    fn open_model(&mut self, model: usize, new: bool) -> Result<()> {
        let project = self.document();
        let (existing_id, mut model) = copy_model(project, model)?;
        let id = if let Some(id) = existing_id.filter(|_| !new) {
            id
        } else {
            if project.dmx_models.len() >= 128 { return Err("Model limit reached".into()); }
            let number = (1..).find(|number| !project.dmx_models.contains_key(&format!("mpc-model-{number}")))
                .ok_or("Model ID unavailable")?;
            model.name = format!("Custom {number} · {}", model.name);
            model.name = model.name.chars().take_while(|ch| !ch.is_control()).scan(0, |size, ch| {
                *size += ch.len_utf8();
                (*size <= 100).then_some(ch)
            }).collect();
            format!("mpc-model-{number}")
        };
        self.model_draft = Some(ModelDraft { id, model, revision: self.revision() });
        Ok(())
    }

    fn save_model(&mut self) -> Result<usize> {
        let draft = self.model_draft.as_ref().ok_or("Model editor closed")?;
        if draft.revision != self.revision() { return Err("Model changed since editing began".into()); }
        let id = draft.id.clone();
        self.apply_native(Command::UpsertDmxModel { id: id.clone(), model: draft.model.clone() })?;
        self.model_draft = None;
        self.document().dmx_models.keys().position(|key| *key == id).map(|index| index + 3)
            .ok_or_else(|| "Saved model missing".into())
    }
}

#[repr(C)]
pub struct ModelSlot {
    source: u8,
    min: u8,
    max: u8,
    constant: u8,
    fine: u8,
    label: [u8; 59],
}

#[repr(C)]
pub struct ModelView {
    count: u16,
    name: [u8; 62],
    rows: [ModelSlot; 7],
}

fn write_label(destination: &mut [u8], text: &str) {
    let mut bytes = text.len().min(destination.len() - 1);
    while !text.is_char_boundary(bytes) { bytes -= 1; }
    destination[..bytes].copy_from_slice(&text.as_bytes()[..bytes]);
}

#[no_mangle]
pub unsafe extern "C" fn schema_session_model_open(handle: *const Handle, model: usize, new: bool) -> bool {
    handle.as_ref().is_some_and(|handle| handle.shared.with_session(|session| session.open_model(model, new).is_ok()))
}

#[no_mangle]
pub unsafe extern "C" fn schema_session_model_view(handle: *const Handle, page: usize, view: *mut ModelView) -> bool {
    let (Some(handle), Some(view)) = (handle.as_ref(), view.as_mut()) else { return false };
    handle.shared.with_session(|session| {
        let Some(draft) = session.model_draft.as_ref() else { return false };
        *view = std::mem::zeroed();
        view.count = draft.model.slots.len() as u16;
        write_label(&mut view.name, &draft.model.name);
        for (cell, (index, slot)) in view.rows.iter_mut().zip(draft.model.slots.iter().enumerate().skip(page * 7)) {
            cell.source = SOURCES.iter().position(|source| *source == slot.source).unwrap_or(0) as u8;
            (cell.min, cell.max, cell.constant, cell.fine) = (slot.minimum, slot.maximum, slot.constant, slot.fine as u8);
            let source = LABELS[cell.source as usize];
            let name = if slot.name.is_empty() { source } else { &slot.name };
            let detail = if slot.source == Source::Channel { &slot.channel } else { "" };
            let range = if slot.source == Source::Constant {
                slot.constant.to_string()
            } else {
                format!("{}–{}", slot.minimum, slot.maximum)
            };
            let fine = if slot.fine { " fine" } else { "" };
            let title: String = name.chars().take(20).collect();
            let detail: String = detail.chars().take(10).collect();
            let named = if detail.is_empty() { String::new() } else { format!(" · {detail}") };
            write_label(&mut cell.label, &format!("{:03}   {title}{named}    {range}{fine}", index + 1));
        }
        true
    })
}

#[no_mangle]
pub unsafe extern "C" fn schema_session_model_change(
    handle: *const Handle, slot: usize, action: u32, values: *const [u8; 5],
) -> bool {
    let Some(handle) = handle.as_ref() else { return false };
    handle.shared.with_session(|session| {
        let Some(draft) = session.model_draft.as_mut() else { return false };
        let slots = &mut draft.model.slots;
        if slot >= slots.len() { return false; }
        match action {
            0 => {
                let Some(&[source, min, max, constant, fine]) = values.as_ref() else { return false };
                let Some(&selected) = SOURCES.get(usize::from(source)) else { return false };
                let slot = &mut slots[slot];
                if selected == Source::Channel && slot.channel.is_empty() { slot.channel = "Strobe".into(); }
                if slot.source != selected && (slot.name.is_empty() || LABELS.contains(&slot.name.as_str())) {
                    slot.name = LABELS[usize::from(source)].into();
                }
                (slot.source, slot.minimum, slot.maximum, slot.constant, slot.fine) =
                    (selected, min, max, constant, fine != 0);
            }
            1 if slots.len() < CHANNELS => slots.insert(slot + 1, blank_slot(10)),
            2 if slots.len() > 1 => { slots.remove(slot); }
            3 if slot > 0 => slots.swap(slot, slot - 1),
            4 if slot + 1 < slots.len() => slots.swap(slot, slot + 1),
            _ => return false,
        }
        true
    })
}

#[no_mangle]
pub unsafe extern "C" fn schema_session_model_save(handle: *const Handle) -> i32 {
    let Some(handle) = handle.as_ref() else { return -1 };
    handle.shared.with_session(|session| match session.save_model() {
        Ok(index) => index as i32,
        Err(reason) if reason == "Model changed since editing began" => -6,
        Err(reason) if reason.starts_with("Channel collision") => -2,
        Err(reason) if reason.starts_with("Invalid channel range") => -3,
        Err(_) => -1,
    })
}

#[no_mangle]
pub unsafe extern "C" fn schema_session_model_cancel(handle: *const Handle) {
    if let Some(handle) = handle.as_ref() {
        handle.shared.with_session(|session| { session.model_draft = None; });
    }
}

