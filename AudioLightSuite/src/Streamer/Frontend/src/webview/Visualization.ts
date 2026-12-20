// These offsets mirror CVisualizationBridge::WireFrame; update both sides when the protocol changes.
const FRAME_SIZE = 351584;
const MAX_FFT_BINS = 8193;
const BAND_COUNT = 14;
const FFT_RAW_OFFSET = 104;
const FFT_NORMALIZED_OFFSET = 32876;

// -----------------------------------------------------------------------------

export interface SpectralSample {
	endSampleIndex: bigint;
	magnitudes: Float32Array;
}

export interface VisualizationFrame {
	sequence: bigint;
	endSampleIndex: bigint;
	peak: number;
	rms: number;
	bpm: number | null;
	bpmValue: number;
	bands: Float32Array;
	fftRaw: Float32Array;
	fftNormalized: Float32Array;
	preview: Uint8Array;
	previewAvailable: boolean;
	previewAudioActive: boolean;
	previewTemporary: boolean;
	effectColors: (Uint8Array | null)[];
	deviceColors: (Uint8Array | null)[];
	diagnostics: Float32Array;
	processorDetails: (Float32Array | null)[];
	trebleSample: bigint;
	fftFullScale: number;
	spectralHistory: SpectralSample[];
}

interface SharedBufferEvent extends Event {
	additionalData: unknown;
	getBuffer(): ArrayBuffer;
}

interface WebViewBridge {
	addEventListener(name: string, listener: EventListener): void;
	removeEventListener(name: string, listener: EventListener): void;
	postMessage(message: unknown): void;
	releaseBuffer(buffer: ArrayBuffer): void;
}

// -----------------------------------------------------------------------------

export const decodeVisualizationFrame = (buffer: ArrayBuffer): VisualizationFrame => {
	if (buffer.byteLength !== FRAME_SIZE) {
		throw new Error(`Invalid visualization buffer size: ${buffer.byteLength}`);
	}
	const view = new DataView(buffer);
	const version = view.getUint32(0, true);
	const count = view.getUint32(4, true);
	const flags = view.getUint32(8, true);
	const effectCount = view.getUint32(65720, true);
	const historyCount = view.getUint32(70396, true);
	const historyBins = view.getUint32(70400, true);
	const fullScale = view.getFloat32(70404, true);
	const deviceCount = view.getUint32(332648, true);

	// Validate all lengths before constructing typed views over the shared memory.
	if (
		version !== 8 ||
		count > MAX_FFT_BINS ||
		effectCount > 64 ||
		deviceCount > 256 ||
		historyCount > 8 ||
		historyBins > MAX_FFT_BINS ||
		(historyCount > 0 && (historyBins < 2 || !Number.isFinite(fullScale) || fullScale <= 0))
	) {
		throw new Error('Invalid visualization frame');
	}
	// Copy views before acknowledging the frame, because the host may reuse the shared buffer.
	return {
		sequence: view.getBigUint64(16, true),
		endSampleIndex: view.getBigUint64(24, true),
		peak: view.getFloat32(32, true),
		rms: view.getFloat32(36, true),
		bpm: flags & 1 ? view.getFloat32(40, true) : null,
		bpmValue: view.getFloat32(40, true),
		bands: new Float32Array(buffer, 48, BAND_COUNT).slice(),
		fftRaw: new Float32Array(buffer, FFT_RAW_OFFSET, count).slice(),
		fftNormalized: new Float32Array(buffer, FFT_NORMALIZED_OFFSET, count).slice(),
		preview: new Uint8Array(buffer, 65648, 72).slice(),
		previewAvailable: !!(flags & 4),
		previewAudioActive: !!(flags & 8),
		previewTemporary: !!(flags & 16),
		effectColors: Array.from({ length: effectCount }, (_, index) =>
			view.getUint8(65724 + index) ? new Uint8Array(buffer, 65788 + index * 72, 72).slice() : null
		),
		deviceColors: Array.from({ length: deviceCount }, (_, index) =>
			view.getUint8(332652 + index) ? new Uint8Array(buffer, 332908 + index * 72, 72).slice() : null
		),
		diagnostics: new Float32Array(buffer, 351340, 8).slice(),
		processorDetails: Array.from({ length: 2 }, (_, index) =>
			view.getUint32(351564 + index * 4, true) ? new Float32Array(buffer, 351372 + index * 96, 24).slice() : null
		),
		trebleSample: view.getBigUint64(351576, true),
		fftFullScale: fullScale,
		spectralHistory: Array.from({ length: historyCount }, (_, index) => ({
			endSampleIndex: view.getBigUint64(70408 + index * 8, true),
			magnitudes: new Float32Array(buffer, 70472 + index * MAX_FFT_BINS * 4, historyBins).slice()
		}))
	};
};

export const connectVisualization = (onFrame: (frame: VisualizationFrame) => void, onError: (error: string) => void) => {
	const host = (window as Window & { chrome?: { webview?: WebViewBridge } }).chrome?.webview;
	let sharedBuffer: ArrayBuffer | undefined;
	let requestId = 0;
	let awaiting = false;
	let acknowledge = false;
	let reportedReady = false;

	const request = () => {
		if (!host || !sharedBuffer || awaiting) {
			return;
		}
		// Only one frame may be outstanding while the host owns the shared buffer.
		awaiting = true;
		host.postMessage({ command: 'visualization-next', acknowledge });
	};
	const onBuffer = (event: Event) => {
		const shared = event as SharedBufferEvent;
		const metadata = shared.additionalData;

		if (!metadata || typeof metadata !== 'object' || !('kind' in metadata) || metadata.kind !== 'audio-visualization') {
			return;
		}

		// Release any previous shared view before adopting a replacement.
		if (sharedBuffer) {
			host?.releaseBuffer(sharedBuffer);
		}
		sharedBuffer = shared.getBuffer();
		awaiting = false;
		acknowledge = false;
		reportedReady = false;
		request();
	};
	const onMessage = (event: Event) => {
		const message = (event as MessageEvent).data as unknown;

		if (!message || typeof message !== 'object' || !('kind' in message) || message.kind !== 'audio-frame' || !awaiting) {
			return;
		}

		// The next request acknowledges the response after this frame has been copied.
		awaiting = false;
		acknowledge = true;
		try {
			if ('available' in message && message.available === true && sharedBuffer) {
				onFrame(decodeVisualizationFrame(sharedBuffer));
				if (!reportedReady) {
					reportedReady = true;
					host?.postMessage({ command: 'visualization-consumed' });
				}
			}
			requestId = requestAnimationFrame(request);
		} catch (error) {
			host?.postMessage({ command: 'visualization-error', error: error instanceof Error ? error.message : String(error) });
			onError(error instanceof Error ? error.message : 'Invalid visualization frame');
		}
	};

	host?.addEventListener('sharedbufferreceived', onBuffer);
	host?.addEventListener('message', onMessage);
	host?.postMessage({ command: 'visualization-ready', version: 8 });
	return () => {
		cancelAnimationFrame(requestId);
		host?.removeEventListener('sharedbufferreceived', onBuffer);
		host?.removeEventListener('message', onMessage);
		if (sharedBuffer) {
			host?.releaseBuffer(sharedBuffer);
		}
	};
};
