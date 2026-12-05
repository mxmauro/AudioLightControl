const RETRY_DELAY_SECONDS = 5;
const MONITOR_INTERVAL_MS = 4000;
const MONITOR_TIMEOUT_MS = 3000;
const MAX_MONITOR_FAILURES = 2;

// -----------------------------------------------------------------------------

export const retryCompatibility = async (
	check: () => Promise<void>,
	signal: AbortSignal,
	onCountdown: (seconds: number | null) => void,
	wait: (signal: AbortSignal) => Promise<void> = waitOneSecond
): Promise<void> => {
	// Retry only the compatibility check; later connection failures are handled by the caller.
	while (true) {
		signal.throwIfAborted();
		onCountdown(null);
		try {
			await check();
		} catch {
			signal.throwIfAborted();
			for (let seconds = RETRY_DELAY_SECONDS; seconds > 0; seconds -= 1) {
				signal.throwIfAborted();
				onCountdown(seconds);
				await wait(signal);
			}
			continue;
		}
		signal.throwIfAborted();
		return;
	}
};

export const waitForReconnect = async (
	signal: AbortSignal,
	onCountdown: (seconds: number) => void,
	wait: (signal: AbortSignal) => Promise<void> = waitOneSecond
): Promise<void> => {
	// Let a requested reboot begin before checking whether the device is available again.
	for (let seconds = RETRY_DELAY_SECONDS; seconds > 0; seconds -= 1) {
		signal.throwIfAborted();
		onCountdown(seconds);
		await wait(signal);
	}
	signal.throwIfAborted();
};

export const monitorConnection = async (
	check: (signal: AbortSignal) => Promise<void>,
	signal: AbortSignal,
	isPaused: () => boolean,
	onLost: () => void,
	wait: (signal: AbortSignal) => Promise<void> = waitForMonitorInterval
): Promise<void> => {
	// Require consecutive failed probes so a single slow response does not end the session.
	let failures = 0;
	try {
		while (!signal.aborted) {
			await wait(signal);
			signal.throwIfAborted();
			if (isPaused()) {
				failures = 0;
				continue;
			}
			try {
				await check(AbortSignal.any([signal, AbortSignal.timeout(MONITOR_TIMEOUT_MS)]));
				failures = 0;
			} catch {
				signal.throwIfAborted();
				if (isPaused()) {
					failures = 0;
					continue;
				}
				failures += 1;
				if (failures >= MAX_MONITOR_FAILURES) {
					onLost();
					return;
				}
			}
		}
	} catch {
		// Stopping a session cancels an outstanding timer or probe.
	}
};

// -----------------------------------------------------------------------------

const waitOneSecond = (signal: AbortSignal): Promise<void> => {
	return waitForInterval(signal, 1000);
};

const waitForMonitorInterval = (signal: AbortSignal): Promise<void> => {
	return waitForInterval(signal, MONITOR_INTERVAL_MS);
};

const waitForInterval = (signal: AbortSignal, milliseconds: number): Promise<void> => {
	return new Promise((resolve, reject) => {
		const timer = setTimeout(() => {
			signal.removeEventListener('abort', abort);
			resolve();
		}, milliseconds);
		const abort = (): void => {
			clearTimeout(timer);
			reject(new Error('Cancelled'));
		};
		signal.addEventListener('abort', abort, { once: true });
	});
};
