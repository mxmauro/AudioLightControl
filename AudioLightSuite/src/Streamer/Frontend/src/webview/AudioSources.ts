import { callDashboard } from './HostCommands.ts';

// -----------------------------------------------------------------------------

export interface AudioSource {
	index: number;
	name: string;
	selected: boolean;
}

export interface AudioSources {
	generation: number;
	status: number;
	sources: AudioSource[];
}

interface WebViewBridge {
	addEventListener(name: string, listener: EventListener): void;
	removeEventListener(name: string, listener: EventListener): void;
	postMessage(message: unknown): void;
}

// -----------------------------------------------------------------------------

export const connectAudioSources = (onUpdate: (sources: AudioSources) => void, onError: (message: string) => void = () => {}) => {
	const host = (window as Window & { chrome?: { webview?: WebViewBridge } }).chrome?.webview;
	let generation = 0;
	let disposed = false;
	let selectQueue = Promise.resolve();

	// Reject incomplete snapshots before updating the source list used by selection commands.
	const onMessage = (event: Event) => {
		const data: unknown = (event as MessageEvent).data;

		if (
			!data ||
			typeof data !== 'object' ||
			!('kind' in data) ||
			data.kind !== 'audio-sources' ||
			!('generation' in data) ||
			!Number.isSafeInteger(data.generation) ||
			!('status' in data) ||
			typeof data.status !== 'number' ||
			!('sources' in data) ||
			!Array.isArray(data.sources) ||
			!data.sources.every(
				(source: unknown) =>
					source &&
					typeof source === 'object' &&
					'index' in source &&
					Number.isSafeInteger(source.index) &&
					'name' in source &&
					typeof source.name === 'string' &&
					'selected' in source &&
					typeof source.selected === 'boolean'
			)
		) {
			return;
		}
		// Source indices are valid only for the generation in which they were reported.
		generation = data.generation as number;
		onUpdate({ generation, status: data.status, sources: data.sources as AudioSource[] });
	};
	const refresh = () => host?.postMessage({ command: 'audio-sources' });

	host?.addEventListener('message', onMessage);
	refresh();
	const interval = window.setInterval(refresh, 1000);

	return {
		select: (index: number) => {
			const command = { command: 'select-audio-source', generation, index };

			// Serialize changes while retaining the generation associated with the chosen index.
			selectQueue = selectQueue.then(async () => {
				if (!disposed) {
					try {
						await callDashboard(command);
					} catch (error) {
						if (!disposed) {
							onError(error instanceof Error ? error.message : 'Unable to select the audio source.');
							refresh();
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
