import { type EffectMetadata, type EffectPreviewRequest, formatEffectsPreview, type LightingDraft } from '../utils/EffectModel.ts';
import { callDashboard } from './HostCommands.ts';

// -----------------------------------------------------------------------------

interface WebViewBridge {
	addEventListener(name: string, listener: EventListener): void;
	removeEventListener(name: string, listener: EventListener): void;
	postMessage(message: unknown): void;
}

export interface BuilderEvents {
	metadata: (metadata: EffectMetadata) => void;
	paste: (draft: LightingDraft) => void;
	error: (message: string) => void;
	previewLabel: (label: string) => void;
	smallPreviews?: (frames: Record<string, number[]>) => void;
	closeRequested?: () => void;
}

// -----------------------------------------------------------------------------

const isMetadata = (value: unknown): value is EffectMetadata => {
	if (!value || typeof value !== 'object' || Array.isArray(value)) {
		return false;
	}

	// Check the parameter definitions before rendering controls from native metadata.
	return Object.values(value).every((parameters: unknown) => {
		if (!parameters || typeof parameters !== 'object' || Array.isArray(parameters)) {
			return false;
		}
		return Object.entries(parameters).every(
			([name, definition]: [string, unknown]) =>
				!!definition &&
				typeof definition === 'object' &&
				'type' in definition &&
				((name === '$outputs' &&
					definition.type === 'outputs' &&
					'channels' in definition &&
					Array.isArray(definition.channels) &&
					definition.channels.every(
						(channel: unknown) =>
							typeof channel === 'string' && ['rgb', 'rgb-strip', 'white', 'uv', 'dimmer', 'pan', 'tilt', 'strobe'].includes(channel)
					)) ||
					(name !== '$outputs' &&
						(definition.type === 'number' ||
							definition.type === 'color' ||
							definition.type === 'palette' ||
							definition.type === 'direction' ||
							definition.type === 'boolean'))) &&
				(!('min' in definition) || typeof definition.min === 'number') &&
				(!('max' in definition) || typeof definition.max === 'number') &&
				(!('legacySpeedBaseMs' in definition) ||
					(typeof definition.legacySpeedBaseMs === 'number' && Number.isFinite(definition.legacySpeedBaseMs)))
		);
	});
};

export const loadEffectMetadata = async (): Promise<EffectMetadata> => {
	const metadata = await callDashboard({ command: 'effect-metadata' });

	if (!isMetadata(metadata)) {
		throw new Error('Invalid effect metadata.');
	}
	return metadata;
};

export const connectBuilder = (events: BuilderEvents) => {
	const host = (window as Window & { chrome?: { webview?: WebViewBridge } }).chrome?.webview;
	let disposed = false;
	let opening = false;
	const onMessage = (event: Event) => {
		const message: unknown = (event as MessageEvent).data;

		if (!message || typeof message !== 'object' || !('kind' in message)) {
			return;
		}
		if (message.kind === 'window-close-requested') {
			events.closeRequested?.();
		} else if (message.kind === 'builder-error' && 'error' in message && typeof message.error === 'string') {
			events.error(message.error);
		} else if (message.kind === 'builder-preview-label' && 'label' in message && typeof message.label === 'string') {
			events.previewLabel(message.label);
		} else if (message.kind === 'builder-small-previews' && 'frames' in message && message.frames && typeof message.frames === 'object') {
			const frames: Record<string, number[]> = {};

			for (const [key, value] of Object.entries(message.frames)) {
				if (
					Array.isArray(value) &&
					value.length === 72 &&
					value.every((n: unknown) => Number.isInteger(n) && Number(n) >= 0 && Number(n) <= 255)
				) {
					frames[key] = value;
				}
			}
			events.smallPreviews?.(frames);
		}
	};

	host?.addEventListener('message', onMessage);
	return {
		open: async () => {
			if (opening || disposed) {
				return;
			}
			// Starting the builder also starts native preview resources.
			opening = true;
			try {
				const metadata = await callDashboard({ command: 'builder-metadata' });

				// Release a preview that finished opening after the client was disposed.
				if (disposed) {
					host?.postMessage({ command: 'builder-close' });
				} else if (isMetadata(metadata)) {
					events.metadata(metadata);
				} else {
					host?.postMessage({ command: 'builder-close' });
					throw new Error('Invalid effect metadata.');
				}
			} catch (error) {
				if (!disposed) {
					events.error(error instanceof Error ? error.message : 'Unable to open the effect builder.');
				}
			} finally {
				opening = false;
			}
		},
		paste: async () => {
			try {
				const value = await callDashboard({ command: 'builder-paste' });

				if (!disposed && value && typeof value === 'object' && 'type' in value && typeof value.type === 'string' && 'effects' in value) {
					events.paste(value as LightingDraft);
				}
			} catch (error) {
				if (!disposed) {
					events.error(error instanceof Error ? error.message : 'Unable to read the clipboard.');
				}
			}
		},
		preview: (lighting: LightingDraft, selected: number, playlist: boolean) =>
			host?.postMessage({ command: 'builder-preview', lighting, selected, playlist }),
		smallPreviews: (items: EffectPreviewRequest[]) => host?.postMessage({ command: 'builder-small-previews', items }),
		close: () => host?.postMessage({ command: 'builder-close' }),
		confirmWindowClose: () => host?.postMessage({ command: 'window-close-confirmed' }),
		copy: async (lighting: LightingDraft): Promise<boolean> => {
			try {
				await callDashboard({ command: 'builder-copy', jsonText: formatEffectsPreview(lighting) });
				return !disposed;
			} catch (error) {
				if (!disposed) {
					events.error(error instanceof Error ? error.message : 'Unable to write to the clipboard.');
				}
				return false;
			}
		},
		dispose: () => {
			disposed = true;
			host?.removeEventListener('message', onMessage);
		}
	};
};
