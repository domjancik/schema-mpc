use crate::{bridge::Handle, Result, Session};
use schema_rs::{engine::{Command, Engine}, model::Node, scenic};
use serde_json::Value;

const STACK_PAGE_ROWS: usize = 5;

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

fn stack_rows(session: &Session, fixture: usize) -> Vec<Row<'_>> {
    let project = session.document();
    let mut tree = Vec::new();
    if let Some(stack) = project.fixtures.get(fixture)
        .and_then(|fixture| project.content.get(&fixture.id))
        .and_then(|layers| layers.first()).and_then(Option::as_ref)
    {
        rows(&stack.root, None, 0, &mut tree);
    }
    tree
}

fn stack_page_row(tree_len: usize, selected: usize, row: usize) -> Option<usize> {
    let selected = selected.min(tree_len.saturating_sub(1));
    let index = selected / STACK_PAGE_ROWS * STACK_PAGE_ROWS + row;
    (row < STACK_PAGE_ROWS && index < tree_len && index < 64).then_some(index)
}

impl Session {
    fn local_edit(&mut self, fixture: usize, block: usize, field: usize,
                  candidate: usize, action: u32, value: f32, address: u16) -> Result<usize> {
        let project = self.document();
        let fixture = project.fixtures.get(fixture).ok_or("Choose an existing fixture")?;
        let fixture_id = fixture.id.clone();
        if action == 6 {
            let mut draft = Engine::new(project.clone())?;
            let mut fixture = fixture.clone();
            fixture.address = address;
            draft.apply(Command::SetFixture { fixture })?;
            self.replace(self.revision(), draft.project().clone())?;
            return Ok(block);
        }
        let behavior = || {
            if action == 7 {
                return Ok("Modify.Value.Clamp".to_owned());
            }
            scenic::catalog().get(candidate).map(|item| item.key.to_owned())
                .ok_or_else(|| "Choose a block type".to_owned())
        };
        let stack = project.content.get(&fixture_id).and_then(|layers| layers.first())
            .and_then(Option::as_ref);
        let Some(stack) = stack else {
            if action != 1 && action != 7 {
                return Err("Use Add to start the stack".into());
            }
            let key = behavior()?;
            let stack = scenic::parse(&format!("name: Stack\nstack:\n  {key}: {{}}\n"))?;
            let mut draft = Engine::new(project.clone())?;
            draft.apply(Command::ReplaceLayer { fixture: fixture_id, layer: 0, stack: Some(stack) })?;
            self.replace(self.revision(), draft.project().clone())?;
            return Ok(0);
        };
        let mut tree = Vec::new();
        rows(&stack.root, None, 0, &mut tree);
        let row = slot(&tree, block).ok_or("Choose a block")?;
        let block = block.min(tree.len() - 1);
        let node = row.node.id;
        if matches!(action, 4 | 5) {
            let parent = row.parent.ok_or("The root has no siblings")?;
            let index = parent.children.iter().position(|sibling| sibling.id == node)
                .ok_or("Choose a sibling")?;
            let other = if action == 5 { index.checked_add(1) } else { index.checked_sub(1) }
                .filter(|index| *index < parent.children.len())
                .ok_or("There is no sibling in that direction")?;
            let mut draft = project.clone();
            let root = &mut draft.content.get_mut(&fixture_id).unwrap()[0].as_mut().unwrap().root;
            root.find_mut(parent.id).unwrap().children.swap(index, other);
            let mut reordered = Vec::new();
            rows(root, None, 0, &mut reordered);
            let selection = reordered.iter().position(|row| row.node.id == node).unwrap();
            self.replace(self.revision(), draft)?;
            return Ok(selection);
        }
        let previous_last_input = row.node.children.last().map(|child| child.id);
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
                Command::SetProperty { fixture: fixture_id.clone(), layer: 0, node, key: key.clone(), value }
            }
            1 => Command::AddInput { index: None, fixture: fixture_id.clone(), layer: 0, node, behavior: behavior()? },
            2 | 7 => Command::WrapNode { fixture: fixture_id.clone(), layer: 0, node, behavior: behavior()? },
            3 => Command::DeleteNode { fixture: fixture_id.clone(), layer: 0, node, branch: false },
            _ => return Err("Choose an edit".into()),
        };
        let mut draft = Engine::new(project.clone())?;
        draft.apply(command)?;
        let mut edited = Vec::new();
        if let Some(stack) = draft.project().content.get(&fixture_id).and_then(|layers| layers.first()).and_then(Option::as_ref) {
            rows(&stack.root, None, 0, &mut edited);
        }
        let selection = if action == 1 {
            edited.iter().position(|entry| {
                entry.parent.is_some_and(|parent| {
                    parent.id == node && parent.children.last().is_some_and(|last| {
                        entry.node.id == last.id && Some(last.id) != previous_last_input
                    })
                })
            }).unwrap_or(block)
        } else {
            block.min(edited.len().saturating_sub(1))
        };
        self.replace(self.revision(), draft.project().clone())?;
        Ok(selection)
    }

    fn label(&self, kind: u32, fixture: usize, block: usize, field: usize, candidate: usize) -> String {
        if kind == 2 {
            return scenic::catalog().get(candidate).map_or("Choose type", |item| display_name(item.key)).to_owned();
        }
        let Some(patch) = self.document().fixtures.get(fixture) else { return "No fixture".into() };
        if kind == 3 {
            return format!("DMX {}", patch.address);
        }
        let tree = stack_rows(self, fixture);
        if (6..11).contains(&kind) {
            return stack_page_row(tree.len(), block, (kind - 6) as usize)
                .map_or_else(String::new, |index| {
                    let row = &tree[index];
                    let mark = if index == block.min(tree.len() - 1) { ">" } else { "·" };
                    let indent = "  ".repeat(row.depth.min(5));
                    format!("{mark} {indent}{}", display_name(&row.node.behavior))
                });
        }
        if tree.is_empty() {
            return "Empty stack".into();
        }
        let block = block.min(tree.len() - 1);
        let block = match kind {
            4 if block > 0 => block - 1,
            5 if block + 1 < tree.len() => block + 1,
            4 | 5 => return "—".into(),
            _ => block,
        };
        let row = &tree[block];
        if kind == 1 {
            return row.node.properties.iter().nth(field)
                .map_or_else(|| "No property".into(), |(key, value)| format!("{key} {}", value));
        }
        let indentation = ".".repeat(row.depth.min(5));
        format!("{} {}{}", block + 1, indentation, display_name(&row.node.behavior))
    }
}

#[no_mangle]
pub unsafe extern "C" fn schema_session_edit(
    handle: *const Handle, fixture: usize, block: usize, field: usize,
    candidate: usize, action: u32, value: f32, address: u16,
) -> i32 {
    let Some(handle) = handle.as_ref() else { return -1 };
    handle.shared.with_session(|session| session.local_edit(fixture, block, field, candidate, action, value, address))
        .map_or(-1, |selection| selection as i32)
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

#[no_mangle]
pub unsafe extern "C" fn schema_session_stack_row(
    handle: *const Handle, fixture: usize, selected: usize, row: usize,
) -> i32 {
    let Some(handle) = handle.as_ref() else { return -1 };
    handle.shared.with_session(|session| {
        stack_page_row(stack_rows(session, fixture).len(), selected, row)
            .map_or(-1, |index| index as i32)
    })
}

#[no_mangle]
pub unsafe extern "C" fn schema_session_step(
    handle: *const Handle, fixture: usize, block: usize, step: i32,
) -> usize {
    let Some(handle) = handle.as_ref() else { return block };
    handle.shared.with_session(|session| {
        let last = stack_rows(session, fixture).len().saturating_sub(1);
        block.min(last).saturating_add_signed(step as isize).min(last)
    })
}

#[no_mangle]
pub extern "C" fn schema_session_candidate(category: u32, position: f32) -> usize {
    let candidates = || scenic::catalog().iter().enumerate().filter(|(_, item)| match category {
        1 => item.key.contains(".Audio."),
        2 => item.key.starts_with("Modify.Value."),
        3 => item.key.starts_with("Combine."),
        4 => item.key.starts_with("Create.Value.") && !item.key.contains(".Audio."),
        _ => true,
    });
    let last = candidates().count().saturating_sub(1);
    let selected = (position.clamp(0.0, 1.0) * last as f32).round() as usize;
    candidates().nth(selected).map_or(usize::MAX, |(index, _)| index)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn stack_rows_refresh_after_wrapping_and_leave_unused_rows_blank() {
        let mut session = Session::new().unwrap();
        let clamp = scenic::catalog().iter().position(|item| item.key == "Modify.Value.Clamp").unwrap();
        assert_eq!(session.label(6, 0, 0, 0, clamp), "> PeakPower");
        assert_eq!(session.label(7, 0, 0, 0, clamp), "");
        session.local_edit(0, 0, 0, clamp, 2, 0.0, 1).unwrap();
        assert_eq!(session.label(6, 0, 1, 0, clamp), "· Clamp");
        assert_eq!(session.label(7, 0, 1, 0, clamp), ">   PeakPower");
        for _ in 0..4 {
            session.local_edit(0, 0, 0, clamp, 2, 0.0, 1).unwrap();
        }
        assert_eq!(session.label(6, 0, 5, 0, clamp), ">           PeakPower");
        assert_eq!(session.label(7, 0, 5, 0, clamp), "");
    }

    #[test]
    fn native_move_swaps_siblings_and_preserves_their_subtrees() {
        let mut session = Session::new().unwrap();
        let candidate = |key| scenic::catalog().iter().position(|item| item.key == key).unwrap();
        let add = candidate("Combine.Add");
        let clamp = candidate("Modify.Value.Clamp");
        session.local_edit(0, 0, 0, add, 2, 0.0, 1).unwrap();
        session.local_edit(0, 0, 0, clamp, 1, 0.0, 1).unwrap();
        session.local_edit(0, 1, 0, clamp, 2, 0.0, 1).unwrap();
        let root = |session: &Session| {
            let project = session.document();
            project.content[&project.fixtures[0].id][0].as_ref().unwrap().root.clone()
        };
        let before = root(&session);
        let selected = session.local_edit(0, 1, 0, clamp, 5, 0.0, 1).unwrap();
        let after = root(&session);
        assert_eq!(after.children.len(), 2);
        assert_eq!(after.children[0].id, before.children[1].id);
        assert_eq!(after.children[1].id, before.children[0].id);
        assert_eq!(after.children[1].children[0].id, before.children[0].children[0].id);
        assert_eq!(selected, 2);
    }

    #[test]
    fn empty_fixture_can_be_repatched_and_started_from_the_native_editor() {
        let mut session = Session::new().unwrap();
        let mut project = session.document().clone();
        project.content.get_mut(&project.fixtures[0].id).unwrap()[0] = None;
        session.replace(session.revision(), project).unwrap();

        assert!(session.local_edit(0, 0, 0, 0, 6, 0.0, 2).is_err());
        assert_eq!(session.label(3, 0, 0, 0, 0), "DMX 1");
        session.local_edit(0, 0, 0, 0, 6, 0.0, 512).unwrap();
        assert_eq!(session.label(3, 0, 0, 0, 0), "DMX 512");
        let audio = schema_session_candidate(1, 0.0);
        let key = scenic::catalog()[audio].key;
        assert!(key.contains(".Audio."));
        assert_eq!(session.local_edit(0, 0, 0, audio, 1, 0.0, 0).unwrap(), 0);
        assert_eq!(session.label(0, 0, 0, 0, audio), format!("1 {}", display_name(key)));
    }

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
