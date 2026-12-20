import assert from 'node:assert/strict';
import { connectAudioSources } from '../src/Streamer/Frontend/src/webview/AudioSources.ts';

// -----------------------------------------------------------------------------

const handlers = new Map();
const messages = [];
const commands = [];
let interval;
// Simulate the WebView host so source selection and notifications can be tested independently.
globalThis.window = {
    chrome: {
        webview: {
            hostObjects: {
                dashboard: {
                    request: async (value) => {
                        commands.push(JSON.parse(value));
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
const connection = connectAudioSources((state) => states.push(state));
assert.deepEqual(messages.pop(), { command: 'audio-sources' });
handlers.get('message')({
    data: {
        kind: 'audio-sources',
        generation: 1,
        status: 2,
        sources: [{ index: 0, name: 'Loopback', selected: true }]
    }
});
assert.equal(states.length, 1);
connection.select(0);
await new Promise((resolve) => setTimeout(resolve, 0));
assert.deepEqual(commands.pop(), {
    command: 'select-audio-source',
    generation: 1,
    index: 0
});
handlers.get('message')({
    data: {
        kind: 'audio-sources',
        generation: 2,
        status: 2,
        sources: [{ index: 0, name: null, selected: true }]
    }
});
assert.equal(states.length, 1, 'invalid messages must be ignored');
connection.select(-1);
await new Promise((resolve) => setTimeout(resolve, 0));
assert.deepEqual(commands.pop(), {
    command: 'select-audio-source',
    generation: 1,
    index: -1
});
interval();
assert.deepEqual(messages.pop(), { command: 'audio-sources' });
connection.dispose();
assert.equal(handlers.size, 0);
assert.equal(interval, undefined);
console.log('Audio source frontend tests passed');
