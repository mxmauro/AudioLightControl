import { callDashboard } from './HostCommands.ts';

// -----------------------------------------------------------------------------

export interface Device {
	index: number;
	name: string;
	type: string;
	status: string;
	manual: boolean;
}

export interface DeviceState {
	generation: string;
	configPath: string;
	devices: Device[];
	trebleParameterized: boolean;
}

interface WebViewBridge {
	addEventListener(name: string, listener: EventListener): void;
	removeEventListener(name: string, listener: EventListener): void;
	postMessage(message: unknown): void;
}

// -----------------------------------------------------------------------------

export const connectDevices = (
	onState: (state: DeviceState) => void,
	onError: (message: string) => void,
	onConfigurationPending: (pending: boolean) => void = () => {}
) => {
	const host = (window as Window & { chrome?: { webview?: WebViewBridge } }).chrome?.webview;
	let generation = '';
	let disposed = false;
	let actionQueue = Promise.resolve();
	let configurationPending = false;

	// Accept only complete device snapshots so indices stay tied to their generation.
	const onMessage = (event: Event) => {
		const message: unknown = (event as MessageEvent).data;

		if (!message || typeof message !== 'object' || !('kind' in message)) {
			return;
		}
		if (message.kind === 'dashboard-error' && 'error' in message && typeof message.error === 'string') {
			onError(message.error);
			return;
		}
		if (message.kind === 'configuration-finished') {
			configurationPending = false;
			onConfigurationPending(false);
			if ('error' in message && typeof message.error === 'string' && message.error) {
				onError(message.error);
			}
			return;
		}
		if (message.kind !== 'device-state' || !('state' in message) || !message.state || typeof message.state !== 'object') {
			return;
		}
		const value = message.state;

		if (
			!('generation' in value) ||
			typeof value.generation !== 'string' ||
			!('configPath' in value) ||
			typeof value.configPath !== 'string' ||
			!('devices' in value) ||
			!Array.isArray(value.devices) ||
			!value.devices.every(
				(device: unknown) =>
					device &&
					typeof device === 'object' &&
					'index' in device &&
					Number.isSafeInteger(device.index) &&
					'name' in device &&
					typeof device.name === 'string' &&
					'type' in device &&
					typeof device.type === 'string' &&
					'status' in device &&
					typeof device.status === 'string' &&
					'manual' in device &&
					typeof device.manual === 'boolean'
			)
		) {
			return;
		}
		generation = value.generation;
		onState({
			generation,
			configPath: value.configPath,
			devices: value.devices as Device[],
			trebleParameterized: 'trebleParameterized' in value && value.trebleParameterized === true
		});
	};
	const refresh = () => host?.postMessage({ command: 'device-state' });

	host?.addEventListener('message', onMessage);
	refresh();
	const interval = window.setInterval(refresh, 1000);

	return {
		selectConfiguration: async () => {
			if (disposed || configurationPending) {
				return;
			}
			// Block repeat requests immediately, before the native dialog thread starts.
			configurationPending = true;
			onConfigurationPending(true);
			try {
				await callDashboard({ command: 'select-configuration' });
			} catch (error) {
				if (!disposed) {
					configurationPending = false;
					onConfigurationPending(false);
					onError(error instanceof Error ? error.message : 'Unable to open the configuration file chooser.');
				}
			}
		},
		manualAction: (action: 'color' | 'brighter' | 'darker' | 'automatic', targets: number[], color: number[]) => {
			const command = { command: 'manual-action', generation, targets: [...targets], action, color: [...color] };

			// Keep rapid slider changes in order and retain the generation at the time of each action.
			actionQueue = actionQueue.then(async () => {
				if (!disposed) {
					try {
						await callDashboard(command);
					} catch (error) {
						if (!disposed) {
							onError(error instanceof Error ? error.message : 'Unable to apply the manual lighting action.');
						}
					}
				}
			});
		},
		dispose: () => {
			disposed = true;
			window.clearInterval(interval);
			host?.removeEventListener('message', onMessage);
		}
	};
};
