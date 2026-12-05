import assert from 'node:assert/strict';
import { after, test } from 'node:test';
import { createServer } from 'vite';

const server = await createServer({
	configFile: false,
	server: { middlewareMode: true },
	optimizeDeps: { noDiscovery: true, include: [] },
	plugins: [
		{
			name: 'mock-transport',
			enforce: 'pre',
			resolveId: (id) => (id === '@mxmauro/iot-comm.js' ? '\0mock-transport' : undefined),
			load: (id) => (id === '\0mock-transport' ? 'export class Client {}' : undefined)
		}
	],
	appType: 'custom'
});
const { checkDeviceCompatibility, getDeviceInfo, probeDeviceAvailability } = await server.ssrLoadModule('/src/core/session.ts');
const { getInputConfigurationValidationErrors, getLightingConfigurationValidationErrors } =
	await server.ssrLoadModule('/src/core/device-config.ts');
const { decodeLightingConfig, encodeLightingConfig } = await server.ssrLoadModule('/src/core/audiolight/config.ts');
const originalFetch = globalThis.fetch;
after(async () => {
	globalThis.fetch = originalFetch;
	await server.close();
});

test('version check accepts supported firmware and rejects incompatible or cancelled requests', async () => {
	globalThis.fetch = async (url, options) => {
		assert.equal(url, 'http://example.local/version');
		assert.equal(options.headers.Accept, 'application/json');
		return Response.json({ project: 'AudioLightNode', version: 'v0.2.0' });
	};
	await checkDeviceCompatibility('example.local');
	globalThis.fetch = async () => Response.json({ project: 'AudioLightNode', version: 'v0.1.0' });
	await assert.rejects(checkDeviceCompatibility('example.local'));
	const controller = new AbortController();
	controller.abort();
	globalThis.fetch = async (_url, options) => {
		options.signal.throwIfAborted();
	};
	await assert.rejects(checkDeviceCompatibility('example.local', controller.signal));
});

test('availability probes use the unthrottled OPTIONS endpoint', async () => {
	globalThis.fetch = async (url, options) => {
		assert.equal(url, 'http://example.local/version');
		assert.equal(options.method, 'OPTIONS');
		return new Response(null, { status: 200 });
	};
	await probeDeviceAvailability('example.local', new AbortController().signal);
	globalThis.fetch = async () => new Response(null, { status: 503 });
	await assert.rejects(probeDeviceAvailability('example.local', new AbortController().signal));
});

test('device info is required and validated', async () => {
	const valid = { device: 'esp32-s3-zero', gpio: { count: 49, reserved: [21] } };
	globalThis.fetch = async (url) => {
		assert.equal(url, 'http://example.local:8080/device/info');
		return Response.json(valid);
	};
	assert.deepEqual(await getDeviceInfo('example.local:8080'), valid);
	for (const value of [
		null,
		{},
		{ ...valid, device: '' },
		{ ...valid, gpio: { count: 0, reserved: [] } },
		{ ...valid, gpio: { count: 129, reserved: [] } },
		{ ...valid, gpio: { count: 49, reserved: [49] } },
		{ ...valid, gpio: { count: 49, reserved: [1, 1] } }
	]) {
		globalThis.fetch = async () => Response.json(value);
		await assert.rejects(getDeviceInfo('example.local:8080'), /Unable to retrieve device information/);
	}
	globalThis.fetch = async () => new Response('', { status: 404 });
	await assert.rejects(getDeviceInfo('example.local:8080'));
	globalThis.fetch = async () => {
		throw new Error('offline');
	};
	await assert.rejects(getDeviceInfo('example.local:8080'));
});

test('GPIO rules apply to input and every lighting output field', () => {
	const gpio = { count: 49, reserved: [21] };
	assert.deepEqual(getInputConfigurationValidationErrors({ resetGpio: 0, irGpio: 48 }, [], gpio), {});
	assert.match(getInputConfigurationValidationErrors({ resetGpio: 21 }, [], gpio).resetGpio, /reserved and cannot be used/);
	assert.match(getInputConfigurationValidationErrors({ irGpio: 49 }, [], gpio).irGpio, /between 0 and 48/);
	for (const output of [
		{ output: 'dmx', txGpio: 21, fixtures: [] },
		{ output: 'rgb5050', redGpio: 21, greenGpio: 21, blueGpio: 21, activeLow: true },
		{ output: 'ws281x', dataGpio: 21, mirrorGpio: 21, ledCount: 1 }
	]) {
		const errors = getLightingConfigurationValidationErrors([output], {}, gpio);
		for (const field of Object.keys(output).filter((key) => key.endsWith('Gpio'))) {
			assert.match(errors[`outputs.0.${field}`], /reserved and cannot be used/);
		}
	}
	const duplicate = getInputConfigurationValidationErrors({ resetGpio: 2, irGpio: 2 }, [], gpio);
	assert.match(duplicate.resetGpio, /already assigned/);
});

test('WS281x mirror GPIO is optional and round-trips through the wire format', () => {
	const gpio = { count: 49, reserved: [21] };
	for (const mirrorGpio of [undefined, 0, 2]) {
		const output = { type: 'ws281x', dataGpio: 1, mirrorGpio, ledCount: 300 };
		const bytes = new Uint8Array(encodeLightingConfig([output]));
		assert.deepEqual([...bytes], [1, 1, 3, 1, mirrorGpio ?? 0xff, 1, 44]);
		assert.deepEqual(decodeLightingConfig(bytes), [output]);
		assert.deepEqual(getLightingConfigurationValidationErrors([{ ...output, output: 'ws281x' }], {}, gpio), {});
	}
	assert.throws(() => decodeLightingConfig(Uint8Array.from([1, 1, 3, 1, 0x80, 0, 1])));
	assert.throws(() => decodeLightingConfig(Uint8Array.from([1, 1, 3, 1, 0xff, 0])));
	assert.throws(() => encodeLightingConfig([{ type: 'ws281x', dataGpio: 1, mirrorGpio: 1, ledCount: 1 }]));
});
