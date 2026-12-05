import assert from 'node:assert/strict';
import { after, test } from 'node:test';
import { createServer } from 'vite';

const server = await createServer({
	configFile: false,
	server: { middlewareMode: true },
	optimizeDeps: { noDiscovery: true, include: [] },
	plugins: [
		{
			name: 'mock-wails-stream',
			enforce: 'pre',
			resolveId: (id) => (id === '@wailsio/runtime' ? '\0mock-wails-stream' : undefined),
			load: (id) => (id === '\0mock-wails-stream' ? 'export const Stream = (name) => globalThis.makeTestStream(name)' : undefined)
		}
	],
	appType: 'custom'
});
const { protectKey, unprotectKey } = await server.ssrLoadModule('/src/core/memory-protection.ts');
after(async () => {
	delete globalThis.makeTestStream;
	await server.close();
});

test('sends binary key frames and clears the received transport buffer', async () => {
	const key = new Uint8Array(32).fill(7);
	let request;
	let response;
	globalThis.makeTestStream = (name) => {
		assert.equal(name, 'memory-protection');
		const socket = {
			close() {},
			send(data) {
				request = data.slice();
				response = new Uint8Array(33);
				response.fill(9, 1);
				queueMicrotask(() => socket.onmessage({ data: response.buffer }));
			}
		};
		queueMicrotask(() => socket.onopen());
		return socket;
	};
	const encrypted = await protectKey(key);
	assert.deepEqual(request, Uint8Array.from([1, ...key]));
	assert.deepEqual(encrypted, new Uint8Array(32).fill(9));
	assert.ok(response.every((byte) => byte === 0));
	await unprotectKey(encrypted);
	assert.equal(request[0], 2);
});

test('rejects malformed frames and cancellation', async () => {
	globalThis.makeTestStream = () => {
		const socket = {
			close() {},
			send() {
				queueMicrotask(() => socket.onmessage({ data: new Uint8Array([1]).buffer }));
			}
		};
		queueMicrotask(() => socket.onopen());
		return socket;
	};
	await assert.rejects(protectKey(new Uint8Array(32)));
	const controller = new AbortController();
	controller.abort();
	await assert.rejects(protectKey(new Uint8Array(32), controller.signal));
	await assert.rejects(protectKey(new Uint8Array(31)));
});

test('does not send a key if the stream opens after cancellation', async () => {
	let socket;
	let sent = false;
	globalThis.makeTestStream = () => {
		socket = {
			close() {},
			send() {
				sent = true;
			}
		};
		return socket;
	};
	const controller = new AbortController();
	const result = protectKey(new Uint8Array(32), controller.signal);
	controller.abort();
	socket.onopen();
	await assert.rejects(result);
	assert.equal(sent, false);
});
