import assert from 'node:assert/strict';
import { after, test } from 'node:test';
import { createServer } from 'vite';

const server = await createServer({
	configFile: false,
	server: { middlewareMode: true },
	optimizeDeps: { noDiscovery: true, include: [] },
	appType: 'custom'
});
const { monitorConnection, retryCompatibility, waitForReconnect } = await server.ssrLoadModule('/src/core/reconnect.ts');
after(() => server.close());

test('retries only after five countdown ticks and stops on compatibility', async () => {
	const controller = new AbortController();
	const counts = [];
	let attempts = 0;
	await retryCompatibility(
		async () => {
			if (++attempts < 3) {
				throw new Error('offline');
			}
		},
		controller.signal,
		(count) => counts.push(count),
		async () => {}
	);
	assert.equal(attempts, 3);
	assert.deepEqual(counts, [null, 5, 4, 3, 2, 1, null, 5, 4, 3, 2, 1, null]);
});

test('cancelling while compatibility is pending ignores a late success', async () => {
	const controller = new AbortController();
	let finish;
	const result = retryCompatibility(
		() =>
			new Promise((resolve) => {
				finish = resolve;
			}),
		controller.signal,
		() => {}
	);
	controller.abort();
	finish();
	await assert.rejects(result);
});

test('cancelling during the countdown stops further checks', async () => {
	const controller = new AbortController();
	let attempts = 0;
	const result = retryCompatibility(
		async () => {
			attempts += 1;
			throw new Error('offline');
		},
		controller.signal,
		() => {},
		async () => {
			controller.abort();
		}
	);
	await assert.rejects(result);
	assert.equal(attempts, 1);
});

test('reboot waits five seconds before reconnecting', async () => {
	const counts = [];
	await waitForReconnect(
		new AbortController().signal,
		(count) => counts.push(count),
		async () => {}
	);
	assert.deepEqual(counts, [5, 4, 3, 2, 1]);
});

test('monitor reports loss after two consecutive failed probes', async () => {
	const controller = new AbortController();
	let checks = 0;
	let lost = 0;
	await monitorConnection(
		async () => {
			checks += 1;
			throw new Error('offline');
		},
		controller.signal,
		() => false,
		() => {
			lost += 1;
		},
		async () => {}
	);
	assert.equal(checks, 2);
	assert.equal(lost, 1);
});

test('monitor resets failures on recovery and stops on cancellation', async () => {
	const controller = new AbortController();
	let checks = 0;
	let lost = 0;
	await monitorConnection(
		async () => {
			checks += 1;
			if (checks === 2) {
				return;
			}
			if (checks === 4) {
				controller.abort();
			}
			throw new Error('offline');
		},
		controller.signal,
		() => false,
		() => {
			lost += 1;
		},
		async () => {}
	);
	assert.equal(checks, 4);
	assert.equal(lost, 0);
});

test('monitor skips probes while paused', async () => {
	const controller = new AbortController();
	let ticks = 0;
	let checks = 0;
	await monitorConnection(
		async () => {
			checks += 1;
		},
		controller.signal,
		() => ticks < 3,
		() => assert.fail('should not report a loss'),
		async () => {
			ticks += 1;
			if (ticks === 4) {
				controller.abort();
			}
		}
	);
	assert.equal(checks, 1);
});
