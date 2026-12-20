import assert from 'node:assert/strict';
import { connectBuilder, loadEffectMetadata } from '../src/Streamer/Frontend/src/webview/BuilderClient.ts';

// -----------------------------------------------------------------------------

const handlers = new Map();
const messages = [];
const commands = [];
let resolveCopy;
let failOpen = false;
const metadata = [];
const pasted = [];
const errors = [];
const previewFrames = [];
let closeRequests = 0;
// Exercise builder requests with controlled metadata, failures, and delayed replies.
globalThis.window = {
    chrome: {
        webview: {
            hostObjects: {
                dashboard: {
                    request: async (value) => {
                        const command = JSON.parse(value);

                        commands.push(command);
                        if (command.command === 'builder-metadata' || command.command === 'effect-metadata') {
                            if (failOpen) {
                                return JSON.stringify({ ok: false, error: 'Preview unavailable' });
                            }
                            return JSON.stringify({
                                ok: true,
                                value: {
                                    scanner: {
                                        cycleMs: { type: 'number', min: 0, max: 3600000, default: 3300, legacySpeedBaseMs: 3267.9739 },
                                        direction: { type: 'direction', default: 'forward' },
                                        solid: { type: 'boolean', default: false }
                                    }
                                }
                            });
                        }
                        if (command.command === 'builder-paste') {
                            return JSON.stringify({ ok: true, value: { type: 'auto', effects: [] } });
                        }
                        return new Promise((resolve) => {
                            resolveCopy = resolve;
                        });
                    }
                }
            },
            addEventListener: (name, handler) => handlers.set(name, handler),
            removeEventListener: (name) => handlers.delete(name),
            postMessage: (message) => messages.push(message)
        }
    }
};
const catalog = await loadEffectMetadata();
assert.deepEqual(commands.pop(), { command: 'effect-metadata' });
assert.equal(catalog.scanner.cycleMs.default, 3300);
const client = connectBuilder({
    metadata: (value) => metadata.push(value),
    paste: (value) => pasted.push(value),
    error: (value) => errors.push(value),
    previewLabel: () => {},
    smallPreviews: (value) => previewFrames.push(value),
    closeRequested: () => closeRequests++
});
await client.open();
assert.deepEqual(commands.pop(), { command: 'builder-metadata' });
assert.equal(metadata.length, 1);
assert.equal(metadata[0].scanner.cycleMs.legacySpeedBaseMs, 3267.9739);
handlers.get('message')({
    data: {
        kind: 'builder-metadata',
        effects: { scanner: { speed: { type: 'invalid' } } }
    }
});
assert.equal(metadata.length, 1);
const draft = { type: 'auto', effects: [] };
const previewItems = [{ key: 'default:scanner', effect: { id: 'scanner' } }];
client.smallPreviews(previewItems);
assert.deepEqual(messages.pop(), { command: 'builder-small-previews', items: previewItems });
handlers.get('message')({
    data: { kind: 'builder-small-previews', frames: { good: Array(72).fill(127), short: [0], bad: Array(72).fill(256) } }
});
assert.deepEqual(previewFrames, [{ good: Array(72).fill(127) }]);
const result = client.copy(draft);
assert.deepEqual(commands.pop(), {
    command: 'builder-copy',
    jsonText: '"effects": []'
});
resolveCopy(JSON.stringify({ ok: true }));
assert.equal(await result, true);
const playlist = {
    type: 'auto',
    effects: [[{ id: 'scanner' }], [{ id: 'band-spectrum' }]],
    rotation: { minDurationMs: 30000, maxDurationMs: 60000 }
};
const playlistCopy = client.copy(playlist);
const copiedFragment = commands.pop().jsonText;

assert.deepEqual(JSON.parse(`{${copiedFragment}}`), { effects: [['scanner'], ['band-spectrum']], rotation: playlist.rotation });
assert.doesNotMatch(copiedFragment, /"type"/);
resolveCopy(JSON.stringify({ ok: true }));
assert.equal(await playlistCopy, true);
await client.paste();
assert.deepEqual(commands.pop(), { command: 'builder-paste' });
assert.deepEqual(pasted, [draft]);
failOpen = true;
await client.open();
assert.equal(errors.pop(), 'Preview unavailable');
handlers.get('message')({ data: { kind: 'builder-error', error: 'invalid' } });
assert.deepEqual(errors, ['invalid']);
handlers.get('message')({ data: { kind: 'window-close-requested' } });
assert.equal(closeRequests, 1);
client.confirmWindowClose();
assert.deepEqual(messages.pop(), { command: 'window-close-confirmed' });
const pending = client.copy(draft);
client.dispose();
resolveCopy(JSON.stringify({ ok: true }));
assert.equal(await pending, false);
assert.equal(handlers.size, 0);
console.log('Builder client tests passed');
