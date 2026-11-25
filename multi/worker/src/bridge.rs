use crate::{ClockInput, Result, Session, CHANNELS, DEFAULT_ARTNET_TARGET, EXPORT_NAMES, MACRO_NAMES, METERS, MIDI_INPUT_NAMES};
use schema_rs::model::Project;
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::{Arc, Mutex};
use tokio::sync::oneshot;

pub(crate) const MAX_STATE: usize = 256 * 1024;

pub(crate) struct Prepared {
    pub expected: u64,
    pub session: Session,
    pub reply: oneshot::Sender<Result<u64>>,
}

pub(crate) struct Shared {
    session: Mutex<Session>,
    pending: Mutex<Option<Prepared>>,
    web_changed: AtomicBool,
}

impl Shared {
    fn new() -> Result<Arc<Self>> {
        Ok(Arc::new(Self {
            session: Mutex::new(Session::new()?),
            pending: Mutex::new(None),
            web_changed: AtomicBool::new(false),
        }))
    }

    pub fn state(&self) -> (u64, Project) {
        let session = self.session.lock().unwrap();
        (session.revision(), session.document().clone())
    }

    pub(crate) fn with_session<T>(&self, operation: impl FnOnce(&mut Session) -> T) -> T {
        operation(&mut self.session.lock().unwrap())
    }

    pub fn enqueue(&self, prepared: Prepared) -> Result<()> {
        let mut pending = self.pending.lock().unwrap();
        if pending.is_some() {
            return Err("A graph is waiting to activate".into());
        }
        *pending = Some(prepared);
        Ok(())
    }

    fn pulse(&self, values: Option<([f32; METERS], [f32; METERS], [f32; MACRO_NAMES.len()], f32, ClockInput)>,
             exports: Option<[[f32; 2]; EXPORT_NAMES.len()]>, midi: Option<[f32; MIDI_INPUT_NAMES.len()]>)
             -> Result<[u8; CHANNELS]> {
        let pending = self.pending.lock().unwrap().take();
        let mut live = self.session.lock().unwrap();
        if let Some(mut pending) = pending {
            let result = if pending.expected != live.revision() {
                Err("The graph revision has changed".into())
            } else if let Some(next) = live.revision().checked_add(1) {
                pending.session.revision = next;
                *live = pending.session;
                self.web_changed.store(true, Ordering::Release);
                Ok(next)
            } else {
                Err("The graph revision limit was reached".into())
            };
            let _ = pending.reply.send(result);
        }
        if let Some(exports) = exports { live.set_audio_exports(exports)?; }
        if let Some(midi) = midi { live.set_midi_inputs(midi)?; }
        match values {
            Some((peak, rms, macros, dt, clock)) => live.tick_inputs(peak, rms, macros, dt, clock),
            None => Ok([0; CHANNELS]),
        }
    }

    fn restore(&self, bytes: &[u8], legacy: bool) -> Result<()> {
        let mut replacement = Session::new()?;
        let mut project: Project = serde_json::from_slice(bytes).map_err(|err| err.to_string())?;
        // Older builds routed solely through Content/target.txt.
        if legacy { project.output.target = DEFAULT_ARTNET_TARGET.into(); }
        replacement.restore(project)?;
        let mut current = self.session.lock().unwrap();
        replacement.revision = current.revision().checked_add(1).ok_or("Revision limit was reached")?;
        *current = replacement;
        Ok(())
    }
}

pub struct Handle {
    pub(crate) shared: Arc<Shared>,
    pub(crate) server: Mutex<Option<crate::web::Server>>,
}

#[no_mangle]
pub extern "C" fn schema_session_create() -> *mut Handle {
    Shared::new().map(|shared| Box::into_raw(Box::new(Handle { shared, server: Mutex::new(None) })))
        .unwrap_or(std::ptr::null_mut())
}

#[no_mangle]
pub unsafe extern "C" fn schema_session_destroy(handle: *mut Handle) {
    if !handle.is_null() {
        drop(Box::from_raw(handle));
    }
}

#[no_mangle]
pub unsafe extern "C" fn schema_session_take_web_change(handle: *const Handle) -> bool {
    handle.as_ref().is_some_and(|handle| handle.shared.web_changed.swap(false, Ordering::AcqRel))
}

#[no_mangle]
pub unsafe extern "C" fn schema_session_write_state(
    handle: *const Handle, destination: *mut u8, capacity: usize,
) -> usize {
    let Some(handle) = handle.as_ref() else { return 0 };
    let (_, project) = handle.shared.state();
    let Ok(bytes) = serde_json::to_vec(&project) else { return 0 };
    if destination.is_null() || bytes.len() > capacity || bytes.len() > MAX_STATE {
        return 0;
    }
    std::ptr::copy_nonoverlapping(bytes.as_ptr(), destination, bytes.len());
    bytes.len()
}

#[no_mangle]
pub unsafe extern "C" fn schema_session_read_state(
    handle: *const Handle, source: *const u8, length: usize, legacy: bool,
) -> bool {
    let Some(handle) = handle.as_ref() else { return false };
    !source.is_null() && length <= MAX_STATE
        && handle.shared.restore(std::slice::from_raw_parts(source, length), legacy).is_ok()
}

#[no_mangle]
pub unsafe extern "C" fn schema_session_artnet_target(handle: *const Handle) -> u32 {
    handle.as_ref().map_or(0, |handle| handle.shared.with_session(|session| session.artnet_target()))
}

#[no_mangle]
pub unsafe extern "C" fn schema_session_set_artnet_target(handle: *const Handle, address: u32) -> bool {
    handle.as_ref().is_some_and(|handle| handle.shared.with_session(|session| session.set_artnet_target(address).is_ok()))
}
#[no_mangle]
pub unsafe extern "C" fn schema_session_pulse(
    handle: *const Handle, peak: *const f32, rms: *const f32,
    count: usize, macros: *const [f32; MACRO_NAMES.len()],
    dt: f32, bpm: f32, beats: f32, playing: bool, destination: *mut [u8; CHANNELS],
    exports: *const [[f32; 2]; EXPORT_NAMES.len()],
    midi: *const [f32; MIDI_INPUT_NAMES.len()],
) -> bool {
    let Some(handle) = handle.as_ref() else { return false };
    let values = if count == 0 {
        None
    } else if count == METERS && !peak.is_null() && !rms.is_null() && !macros.is_null() {
        let clock = ClockInput {
            beats: beats.is_finite().then_some(f64::from(beats)),
            bpm: (bpm.is_finite() && bpm > 0.0).then_some(f64::from(bpm)),
            playing,
        };
        Some((*peak.cast::<[f32; METERS]>(), *rms.cast::<[f32; METERS]>(), *macros, dt, clock))
    } else {
        return false;
    };
    let Ok(frame) = handle.shared.pulse(values, exports.as_ref().copied(), midi.as_ref().copied()) else { return false };
    if let Some(destination) = destination.as_mut() {
        *destination = frame;
    }
    true
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::net::Ipv4Addr;

    #[test]
    fn explicit_ip_survives_current_state_and_legacy_state_keeps_the_sd_default() {
        let shared = Shared::new().unwrap();
        let address = u32::from(Ipv4Addr::new(192, 168, 1, 106));
        shared.with_session(|session| {
            assert_eq!(session.artnet_target(), 0);
            session.set_artnet_target(address).unwrap();
            assert!(session.set_artnet_target(u32::from(Ipv4Addr::BROADCAST)).is_err());
            assert!(session.set_artnet_target(u32::from(Ipv4Addr::new(224, 0, 0, 1))).is_err());
            assert_eq!(session.artnet_target(), address);
        });
        let encoded = serde_json::to_vec(&shared.state().1).unwrap();
        shared.restore(&encoded, true).unwrap();
        assert_eq!(shared.with_session(|session| session.artnet_target()), 0);
        shared.restore(&encoded, false).unwrap();
        assert_eq!(shared.with_session(|session| session.artnet_target()), address);
        shared.with_session(|session| session.set_artnet_target(0)).unwrap();
        assert_eq!(shared.with_session(|session| session.artnet_target()), 0);
    }
}
