use crate::{bridge::Handle, Result, Session};
use schema_rs::{engine::{Command, Engine}, model::Node, scenic};
use serde_json::Value;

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

impl Session {
    fn local_edit(&mut self, fixture: usize, block: usize, field: usize,
                  candidate: usize, action: u32, value: f32, address: u16) -> Result<u64> {
        let project = self.document();
        let fixture = project.fixtures.get(fixture).ok_or("Choose an existing fixture")?;
        let fixture_id = fixture.id.clone();
        let stack = project.content.get(&fixture_id).and_then(|layers| layers.first())
            .and_then(Option::as_ref).ok_or("The fixture has no stack")?;
        let mut tree = Vec::new();
        rows(&stack.root, None, 0, &mut tree);
        let row = slot(&tree, block).ok_or("Choose a block")?;
        let node = row.node.id;
        let behavior = || scenic::catalog().get(candidate).map(|item| item.key.to_owned())
            .ok_or_else(|| "Choose a block type".to_owned());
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
                Command::SetProperty { fixture: fixture_id, layer: 0, node, key: key.clone(), value }
            }
            1 => Command::AddInput { index: None, fixture: fixture_id, layer: 0, node, behavior: behavior()? },
            2 => Command::WrapNode { fixture: fixture_id, layer: 0, node, behavior: behavior()? },
            3 => Command::DeleteNode { fixture: fixture_id, layer: 0, node, branch: false },
            4 | 5 => {
                let siblings = &row.parent.ok_or("The root has no siblings")?.children;
                let index = siblings.iter().position(|sibling| sibling.id == node).ok_or("Choose a sibling")?;
                let down = action == 5;
                let sibling = if down { siblings.get(index + 1) }
                    else { index.checked_sub(1).and_then(|index| siblings.get(index)) };
                Command::MoveNode { fixture: fixture_id, layer: 0, node,
                    target: sibling.ok_or("There is no sibling in that direction")?.id,
                    branch: false, below: down }
            }
            6 => {
                let mut fixture = fixture.clone();
                fixture.address = address;
                Command::SetFixture { fixture }
            }
            _ => return Err("Choose an edit".into()),
        };
        let mut draft = Engine::new(project.clone())?;
        draft.apply(command)?;
        self.replace(self.revision(), draft.project().clone())
    }

    fn label(&self, kind: u32, fixture: usize, block: usize, field: usize, candidate: usize) -> String {
        if kind == 2 {
            return scenic::catalog().get(candidate).map_or("Choose type", |item| display_name(item.key)).to_owned();
        }
        let project = self.document();
        let Some(fixture) = project.fixtures.get(fixture) else { return "No fixture".into() };
        if kind == 3 {
            return format!("DMX {}", fixture.address);
        }
        let Some(stack) = project.content.get(&fixture.id).and_then(|layers| layers.first()).and_then(Option::as_ref)
            else { return "Empty stack".into() };
        let mut tree = Vec::new();
        rows(&stack.root, None, 0, &mut tree);
        let Some(row) = slot(&tree, block) else { return "No block".into() };
        if kind == 1 {
            return row.node.properties.iter().nth(field)
                .map_or_else(|| "No property".into(), |(key, value)| format!("{key} {}", value));
        }
        let indentation = ".".repeat(row.depth.min(5));
        format!("{} {}{}", block.min(tree.len() - 1) + 1, indentation, display_name(&row.node.behavior))
    }
}

#[no_mangle]
pub unsafe extern "C" fn schema_session_edit(
    handle: *const Handle, fixture: usize, block: usize, field: usize,
    candidate: usize, action: u32, value: f32, address: u16,
) -> bool {
    let Some(handle) = handle.as_ref() else { return false };
    handle.shared.with_session(|session| session.local_edit(fixture, block, field, candidate, action, value, address)).is_ok()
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
pub extern "C" fn schema_session_catalog_size() -> usize {
    scenic::catalog().len()
}

#[cfg(test)]
mod tests {
    use super::*;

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
