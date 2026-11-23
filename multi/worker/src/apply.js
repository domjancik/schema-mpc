'use strict';
const form = document.querySelector('#pair');
const pin = document.querySelector('#pin');
const apply = document.querySelector('#apply');
const status = document.querySelector('#status');
let token = sessionStorage.getItem('schema-token') || '';
async function api(path, body) {
    const headers = {'x-schema-token': token, 'Content-Type': 'application/json'};
    const response = await fetch(path, {headers, method: body ? 'POST' : 'GET',
        body: body ? JSON.stringify(body) : undefined});
    if (!response.ok) throw new Error(await response.text());
    return response.json();
}
async function pair() {
    const state = await api('/mpc/status');
    sessionStorage.setItem('schema-token', token);
    pin.value = '';
    status.textContent = `Paired. Active revision ${state.active}.`;
    apply.disabled = false;
}
form.addEventListener('submit', async event => {
    event.preventDefault();
    token = pin.value;
    try {
        await pair();
    } catch (error) {
        status.textContent = error.message;
    }
});
if (token) pair().catch(error => { status.textContent = error.message; });
apply.addEventListener('click', async () => {
    apply.disabled = true;
    try {
        const state = await api('/mpc/status');
        const result = await api('/mpc/apply', state);
        status.textContent = `MPC is using revision ${result.active}. Save the MPC project to keep it.`;
    } catch (error) {
        status.textContent = error.message;
    } finally {
        apply.disabled = false;
    }
});
