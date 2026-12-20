import assert from 'node:assert/strict';
import { connectDevices } from '../src/Streamer/Frontend/src/webview/Devices.ts';

// -----------------------------------------------------------------------------

const handlers = new Map();
const messages = [];
const commands = [];
const pendingStates = [];
let failNext = false;
let interval;
// Control device replies and notifications without opening the native configuration dialog.
globalThis.window = {
    chrome: {
        webview: {
            hostObjects: {
                dashboard: {
                    request: async (value) => {
                        commands.push(JSON.parse(value));
                        if (failNext) {
                            failNext = false;
                            return JSON.stringify({ ok: false, error: 'Chooser failed' });
                        }
                        return JSON.stringify({ ok: true });
                    }
                }
            },
            addEventListener: (name, handler) => handlers.set(name, handler),
            removeEventListener: (name) => handlers.delete(name),
            postMessage: (message) => messages.push(message)
        }
    },
    setInterval: (handler) => {
        interval = handler;
        return 1;
    },
    clearInterval: () => {
        interval = undefined;
    }
};
const states = [];
const errors = [];
const connection = connectDevices(
    (value) => states.push(value),
    (value) => errors.push(value),
    (value) => pendingStates.push(value)
);
assert.deepEqual(messages.pop(), { command: 'device-state' });
const state = {
    generation: '7',
    configPath: 'config.json',
    devices: [
        {
            index: 0,
            name: 'Lamp',
            type: 'rgb5050',
            status: 'Connected',
            manual: true
        }
    ]
};
handlers.get('message')({ data: { kind: 'device-state', state } });
assert.deepEqual(states, [{ ...state, trebleParameterized: false }]);
handlers.get('message')({
    data: {
        kind: 'device-state',
        state: { ...state, trebleParameterized: true }
    }
});
assert.equal(states[1].trebleParameterized, true);
connection.manualAction('color', [0], [255, 0, 128]);
await new Promise((resolve) => setTimeout(resolve, 0));
assert.deepEqual(commands.pop(), {
    command: 'manual-action',
    generation: '7',
    targets: [0],
    action: 'color',
    color: [255, 0, 128]
});
handlers.get('message')({
    data: { kind: 'device-state', state: { ...state, devices: [{ index: 0 }] } }
});
assert.equal(states.length, 2);
handlers.get('message')({
    data: { kind: 'dashboard-error', error: 'Unavailable' }
});
assert.deepEqual(errors, ['Unavailable']);
const firstSelection = connection.selectConfiguration();
await connection.selectConfiguration();
await firstSelection;
assert.deepEqual(commands.pop(), { command: 'select-configuration' });
assert.equal(commands.length, 0);
assert.deepEqual(pendingStates, [true]);
handlers.get('message')({ data: { kind: 'configuration-finished', error: '' } });
assert.deepEqual(pendingStates, [true, false]);
failNext = true;
await connection.selectConfiguration();
assert.deepEqual(pendingStates, [true, false, true, false]);
assert.equal(errors.at(-1), 'Chooser failed');
interval();
assert.deepEqual(messages.pop(), { command: 'device-state' });
connection.dispose();
assert.equal(interval, undefined);
assert.equal(handlers.size, 0);
console.log('Dashboard device tests passed');
