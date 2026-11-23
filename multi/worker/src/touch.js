'use strict';

const field = id => document.getElementById(id);
const token = sessionStorage.getItem('schema-token');
const editor = field('editor');
const status = field('status');
const apply = field('apply');
const picker = field('picker');
let data, catalog = [], fixtureId, layer = 0, selected, destination;

async function api(path, body) {
    const response = await fetch(path, {
        method: body === undefined ? 'GET' : 'POST',
        headers: {'x-schema-token': token || '', 'Content-Type': 'application/json'},
        body: body === undefined ? undefined : JSON.stringify(body),
    });
    if (response.status === 401)
        throw new Error('Pair from the MPC Studio page first.');
    if (!response.ok) {
        let problem;
        try { problem = await response.json(); } catch {}
        throw new Error(problem?.error || `The MPC rejected this request (${response.status}).`);
    }
    return response.json();
}

function button(label, action, disabled = false) {
    const node = document.createElement('button');
    node.type = 'button';
    node.textContent = label;
    node.disabled = disabled;
    node.onclick = action;
    return node;
}

const layers = () => data.project.content[fixtureId] || [];
const stack = () => layers()[layer];
const name = node => catalog.find(row => row.key === node.behavior)?.name || node.behavior.split('.').at(-1);

function siblings(root, id) {
    if (!root) return null;
    const index = root.children.findIndex(child => child.id === id);
    if (index >= 0) return {parent: root, index};
    for (const child of [...root.children, ...Object.values(root.drivers)]) {
        const found = siblings(child, id);
        if (found) return found;
    }
    return null;
}

function tree(node, prefix = '') {
    const item = document.createElement('li');
    const choose = button(prefix + name(node), () => { selected = node.id; render(); });
    choose.setAttribute('aria-pressed', String(selected === node.id));
    item.append(choose);
    const children = document.createElement('ul');
    for (const child of node.children) children.append(tree(child));
    for (const [property, driver] of Object.entries(node.drivers)) children.append(tree(driver, property + ' driver · '));
    if (children.childElementCount) item.append(children);
    return item;
}

function properties(node) {
    const form = field('properties');
    form.replaceChildren();
    form.onsubmit = null;
    if (!node) return;
    const values = {...catalog.find(row => row.key === node.behavior)?.defaults, ...node.properties};
    const inputs = [];
    for (const [key, value] of Object.entries(values)) {
        if (!['number', 'boolean', 'string'].includes(typeof value)) continue;
        const label = document.createElement('label');
        label.textContent = key;
        const input = document.createElement('input');
        if (typeof value === 'number') {
            input.type = 'number';
            input.step = 'any';
            input.required = true;
        } else if (typeof value === 'boolean') {
            input.type = 'checkbox';
            input.checked = value;
        }
        input.value = String(value);
        label.append(input);
        form.append(label);
        inputs.push({key, value, input});
    }
    if (!inputs.length) {
        form.textContent = 'This block has no editable scalar properties.';
        return;
    }
    const save = button('Save properties');
    save.type = 'submit';
    form.append(save);
    form.onsubmit = event => {
        event.preventDefault();
        const updated = structuredClone(stack());
        const target = SchemaBlocks.find(updated.root, node.id);
        for (const {key, value, input} of inputs) {
            const next = typeof value === 'number' ? input.valueAsNumber :
                typeof value === 'boolean' ? input.checked : input.value;
            if (next !== value) target.properties[key] = next;
        }
        commit({type: 'replace_layer', fixture: fixtureId, layer, stack: updated});
    };
}

function render() {
    const fixtures = field('fixture');
    fixtures.replaceChildren(...data.project.fixtures.map(f => new Option(f.name, f.id)));
    const fixture = data.project.fixtures.find(f => f.id === fixtureId) || data.project.fixtures[0];
    fixtureId = fixtures.value = fixture.id;
    field('address').value = fixture.address;
    const layerSelect = field('layer');
    layerSelect.replaceChildren(...layers().map((value, index) =>
        new Option(value?.name || `Layer ${index + 1} · Empty`, index)));
    if (layer >= layers().length) layer = 0;
    layerSelect.value = layer;
    const root = stack()?.root;
    const node = SchemaBlocks.find(root, selected) || root;
    selected = node?.id;
    const list = document.createElement('ul');
    if (root) list.append(tree(root));
    field('tree').replaceChildren(list);
    const action = field('actions');
    action.replaceChildren(button(root ? 'Add input' : 'Add block', () => openPicker(root ? 'input' : 'root')));
    if (node) {
        const group = siblings(root, node.id);
        action.append(
            button('Wrap block', () => openPicker('below')),
            button('Move up', () => move(group, -1), !group || group.index === 0),
            button('Move down', () => move(group, 1), !group || group.index === group.parent.children.length - 1),
            button('Delete branch', () => commit({type: 'delete_node', fixture: fixtureId, layer, node: node.id, branch: true})),
        );
    }
    action.append(button('Undo', () => commit({type: 'undo'}), !data.snapshot.can_undo));
    properties(node);
}

function move(group, direction) {
    const source = {fixture: fixtureId, layer, node: selected};
    const index = direction === 1 ? group.index + 2 : group.index - 1;
    const target = {fixture: fixtureId, layer, placement: 'input', target: group.parent.id, index};
    const plan = SchemaBlocks.move(data.project, source, target, 'branch', catalog);
    commit(plan.command, plan.selection.node);
}

async function refresh() {
    data = await api('/api/state');
    render();
}

async function commit(command, next = selected) {
    editor.inert = true;
    apply.disabled = true;
    try {
        await api('/api/command', {expected_revision: data.snapshot.revision, command});
        selected = next;
        status.textContent = 'Draft updated. Apply when ready.';
        await refresh();
    } catch (error) {
        status.textContent = error.message;
        await refresh().catch(() => {});
    } finally {
        editor.inert = false;
        apply.disabled = false;
    }
}

function openPicker(placement) {
    destination = {fixture: fixtureId, layer, placement, target: selected};
    field('picker-title').textContent = placement === 'below' ? 'Wrap with a block' : 'Choose a block';
    field('search').value = '';
    search();
    picker.showModal();
    field('search').focus();
}

function search() {
    const query = field('search').value.trim().toLocaleLowerCase();
    const results = catalog.filter(row => `${row.name || ''} ${row.key}`.toLocaleLowerCase().includes(query));
    field('results').replaceChildren(...results.map(row => button(row.name || row.key, () => {
        try {
            const plan = SchemaBlocks.create(data.project, row, destination);
            picker.close();
            commit(plan.command, plan.selection.node);
        } catch (error) {
            field('picker-title').textContent = error.message;
        }
    })));
}

field('fixture').onchange = event => { fixtureId = event.target.value; layer = 0; selected = null; render(); };
field('layer').onchange = event => { layer = Number(event.target.value); selected = null; render(); };
field('patch-form').onsubmit = event => {
    event.preventDefault();
    const fixture = {...data.project.fixtures.find(f => f.id === fixtureId), address: field('address').valueAsNumber};
    commit({type: 'set_fixture', fixture});
};
field('search').oninput = search;
field('close-picker').onclick = () => picker.close();
apply.onclick = async () => {
    apply.disabled = true;
    editor.inert = true;
    try {
        await api('/mpc/apply', await api('/mpc/status'));
        status.textContent = 'Applied. Save the MPC project to keep it.';
    } catch (error) {
        status.textContent = error.message;
    } finally {
        apply.disabled = false;
        editor.inert = false;
    }
};
async function start() {
    try {
        catalog = await api('/api/catalog');
        await refresh();
        editor.hidden = false;
        apply.disabled = false;
    } catch (error) {
        status.textContent = error.message;
    }
}
start();
