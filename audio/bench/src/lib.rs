use schema_rs::model::{Node, Stack};
use serde_json::Value;
use std::ffi::c_void;

const CAPACITY: usize = 16;

#[repr(C)]
#[derive(Clone, Copy, Default)]
struct Step {
    kind: i32,
    index: i32,
    count: i32,
    inputs: [i32; 4],
    values: [f32; 4],
}

#[repr(C)]
#[derive(Default)]
pub struct Plan {
    count: i32,
    steps: [Step; CAPACITY],
}

fn emit(node: &Node, plan: &mut Plan, used: &mut u32) -> Option<i32> {
    let (kind, limit, fields): (i32, usize, &[&str]) = match node.behavior.as_str() {
        "Oscillator" => (1, 0, &["wave", "pitch", "width"]),
        "LFO" => (2, 0, &["rate", "shape", "sync", "division"]),
        "Envelope" => (5, 1, &["attack", "decay", "sustain", "release"]),
        "Add" => (7, 4, &[]),
        "Multiply" => (8, 4, &[]),
        _ => return None,
    };
    let index = node.id.checked_sub(1)?;
    if index >= CAPACITY as u64
        || *used & (1 << index) != 0
        || node.bypassed
        || !node.drivers.is_empty()
        || node.children.len() > limit
        || node.properties.len() != fields.len()
    {
        return None;
    }
    *used |= 1 << index;
    let mut step = Step {
        kind,
        index: index as i32,
        count: node.children.len() as i32,
        ..Step::default()
    };
    for (i, key) in fields.iter().enumerate() {
        let value = node.properties.get(*key)?.as_f64()? as f32;
        if !value.is_finite() {
            return None;
        }
        step.values[i] = value;
    }
    for (i, child) in node.children.iter().enumerate() {
        step.inputs[i] = emit(child, plan, used)?;
    }
    let slot = plan.count;
    *plan.steps.get_mut(slot as usize)? = step;
    plan.count += 1;
    Some(slot)
}

#[no_mangle]
pub unsafe extern "C" fn schema_audio_bench_open(bytes: *const u8, size: usize) -> *mut Stack {
    let bytes = unsafe { std::slice::from_raw_parts(bytes, size) };
    serde_json::from_slice::<Stack>(bytes)
        .map_or(std::ptr::null_mut(), |stack| Box::into_raw(Box::new(stack)))
}

#[no_mangle]
pub unsafe extern "C" fn schema_audio_bench_compile(
    stack: *mut Stack,
    lfo_id: u64,
    rate: f32,
    out: *mut Plan,
) -> bool {
    let stack = unsafe { &mut *stack };
    if let Some(node) = stack.root.find_mut(lfo_id) {
        if let Some(property) = node.properties.get_mut("rate") {
            *property = Value::from(rate);
        } else {
            return false;
        }
    } else {
        return false;
    }
    let mut plan = Plan::default();
    if stack.enabled && emit(&stack.root, &mut plan, &mut 0).is_some() {
        unsafe { out.write(plan) };
        true
    } else {
        false
    }
}

#[no_mangle]
pub unsafe extern "C" fn schema_audio_bench_drop(stack: *mut Stack) {
    drop(unsafe { Box::from_raw(stack) });
}

// The production design can hand the prepared plan straight to the C++ callback.
// This variant measures an optional Rust entry point called once per buffer.
#[no_mangle]
pub unsafe extern "C" fn schema_audio_bench_callback(
    render: unsafe extern "C" fn(*mut c_void),
    state: *mut c_void,
) {
    unsafe { render(state) };
}
