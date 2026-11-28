import { Stream } from '@wailsio/runtime';

// -----------------------------------------------------------------------------

const KEY_SIZE = 32;
const PROTECT_OPERATION = 1;
const UNPROTECT_OPERATION = 2;
const REQUEST_TIMEOUT_MS = 10000;

// -----------------------------------------------------------------------------

export const protectKey = (key: Uint8Array, signal?: AbortSignal): Promise<Uint8Array> => {
	return transformKey(PROTECT_OPERATION, key, signal);
};
export const unprotectKey = (key: Uint8Array, signal?: AbortSignal): Promise<Uint8Array> => {
	return transformKey(UNPROTECT_OPERATION, key, signal);
};

// -----------------------------------------------------------------------------

const transformKey = (operation: number, key: Uint8Array, signal?: AbortSignal): Promise<Uint8Array> => {
	// Exchange raw key bytes over a binary stream rather than Wails' JSON bindings.
	if (key.byteLength !== KEY_SIZE || signal?.aborted) {
		return Promise.reject(new Error('Unable to protect session credentials.'));
	}
	return new Promise((resolve, reject) => {
		const socket = Stream('memory-protection');
		const request = new Uint8Array(KEY_SIZE + 1);
		let settled = false;
		const timeout = setTimeout(() => finish(), REQUEST_TIMEOUT_MS);

		// Resolve once and wipe the owned request even if close, timeout, and cancellation race.
		const finish = (result?: Uint8Array): void => {
			if (settled) {
				result?.fill(0);
				return;
			}
			settled = true;
			clearTimeout(timeout);
			signal?.removeEventListener('abort', abort);
			request.fill(0);
			socket.close();
			if (result) {
				resolve(result);
			} else {
				reject(new Error('Unable to protect session credentials.'));
			}
		};
		const abort = (): void => finish();
		signal?.addEventListener('abort', abort, { once: true });
		socket.binaryType = 'arraybuffer';
		socket.onopen = () => {
			if (settled) {
				return;
			}
			request[0] = operation;
			request.set(key, 1);
			try {
				socket.send(request);
			} catch {
				finish();
			} finally {
				request.fill(0);
			}
		};
		socket.onmessage = (event) => {
			if (!(event.data instanceof ArrayBuffer)) {
				finish();
				return;
			}
			const frame = new Uint8Array(event.data);
			const result = frame.length === KEY_SIZE + 1 && frame[0] === 0 ? frame.slice(1) : undefined;
			frame.fill(0);
			finish(result);
		};
		socket.onerror = () => finish();
		socket.onclose = () => finish();
	});
};
