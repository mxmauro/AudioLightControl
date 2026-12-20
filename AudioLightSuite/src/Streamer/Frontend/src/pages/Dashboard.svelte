<script lang="ts">
import { Check, X } from '@lucide/svelte';
import { onMount } from 'svelte';
import AudioAnalysis from '../components/AudioAnalysis.svelte';
import DevicesPanel from '../components/DevicesPanel.svelte';
import EffectsPanel from '../components/EffectsPanel.svelte';
import ManualColor from '../components/ManualColor.svelte';
import type { EffectBuilderSession, EffectMetadata } from '../utils/EffectModel';
import { hsvToRgb } from '../utils/ManualPalette';
import { type AudioSources, connectAudioSources } from '../webview/AudioSources';
import { connectBuilder, loadEffectMetadata } from '../webview/BuilderClient';
import { connectDevices, type DeviceState } from '../webview/Devices';
import { connectEffectList } from '../webview/EffectList';
import { connectVisualization, type SpectralSample } from '../webview/Visualization';
import EffectBuilder from './EffectBuilder.svelte';
import './Dashboard.css';

// -----------------------------------------------------------------------------

let spectrum: number[] = $state([]);
let bands: number[] = $state([]);
let diagnostics: number[] = $state([]);
let processorDetails: (Float32Array | null)[] = $state.raw([]);
let trebleSample = $state(0n);
let currentBpm: number | null = $state(null);
let currentBpmValue = $state(0);
let audioStatus = $state('Waiting for engine');
let sources: AudioSources | null = $state(null);
let sourceConnection: ReturnType<typeof connectAudioSources> | undefined;
let builderConnection: ReturnType<typeof connectBuilder> | undefined;
let builder: ReturnType<typeof EffectBuilder> | undefined = $state();
let builderMetadata: EffectMetadata | null = $state.raw(null);
let effectMetadata: EffectMetadata = $state.raw({});
let confirmation: 'paste' | 'window-close' | null = $state(null);
let builderSession: EffectBuilderSession | null = $state.raw(null);
let builderError = $state('');
let previewColors: Uint8Array = $state.raw(new Uint8Array());
let smallPreviews: Record<string, number[]> = $state.raw({});
let effectNames: string[] = $state.raw([]);
let effectColors: (Uint8Array | null)[] = $state.raw([]);
let deviceColors: (Uint8Array | null)[] = $state.raw([]);
let spectralHistory: SpectralSample[] = $state.raw([]);
let fftFullScale = $state(0);
let devices: DeviceState | null = $state.raw(null);
let selectedDevices: number[] = $state.raw([]);
let manualHue = $state(0);
let manualSaturation = $state(0);
let manualBrightness = $state(100);

let deviceConnection: ReturnType<typeof connectDevices> | undefined;
let graphicsAvailable: boolean | null = $state(null);
let configurationPending = $state(false);

// -----------------------------------------------------------------------------

// Report graphics support to the host and release the temporary probe context.
onMount(() => {
	const probe = document.createElement('canvas');
	const context = probe.getContext('webgl');

	graphicsAvailable = !!context?.getExtension('OES_texture_float');
	(window as Window & { chrome?: { webview?: { postMessage: (value: unknown) => void } } }).chrome?.webview?.postMessage({
		command: 'graphics-status',
		available: graphicsAvailable
	});
	context?.getExtension('WEBGL_lose_context')?.loseContext();
});

onMount(() => {
	deviceConnection = connectDevices(
		(value) => {
			// Device indices belong to one configuration generation only.
			if (devices?.generation !== value.generation) {
				selectedDevices = value.devices.filter((device) => device.manual).map((device) => device.index);
				deviceColors = [];
			}
			devices = value;
		},
		(error) => {
			builderError = error;
		},
		(pending) => {
			configurationPending = pending;
		}
	);
	return () => deviceConnection?.dispose();
});

const manualAction = (action: 'color' | 'automatic') => {
	const color = hsvToRgb(manualHue, manualSaturation, manualBrightness);

	deviceConnection?.manualAction(action, selectedDevices, color);
};

const selectDevice = (index: number, checked: boolean) => {
	selectedDevices = checked ? [...new Set([...selectedDevices, index])] : selectedDevices.filter((item) => item !== index);
};

const deviceGradient = (colors: Uint8Array | null | undefined) => {
	if (colors?.length !== 72) {
		return '';
	}
	const stops = Array.from({ length: 24 }, (_, index) => {
		const color = `rgb(${colors[index * 3]} ${colors[index * 3 + 1]} ${colors[index * 3 + 2]})`;

		return `${color} ${(index * 100) / 24}% ${((index + 1) * 100) / 24}%`;
	});

	return `linear-gradient(to right, ${stops.join(',')})`;
};

onMount(() => {
	let disposed = false;

	void loadEffectMetadata()
		.then((metadata) => {
			if (!disposed) {
				effectMetadata = metadata;
			}
		})
		.catch(() => {
			// Effect previews remain usable if capability metadata is unavailable.
		});
	return () => {
		disposed = true;
	};
});

onMount(() =>
	connectEffectList((value) => {
		effectNames = value;
	})
);

onMount(() => {
	sourceConnection = connectAudioSources(
		(value) => {
			sources = value;
		},
		(error) => {
			builderError = error;
		}
	);
	return () => sourceConnection?.dispose();
});

onMount(() => {
	builderConnection = connectBuilder({
		metadata: (value) => {
			builderMetadata = value;
			effectMetadata = value;
		},
		paste: (value) => {
			builder?.loadDraft(value);
		},
		error: (value) => {
			builderError = value;
		},
		previewLabel: () => {},
		smallPreviews: (value) => {
			smallPreviews = value;
		},
		closeRequested: () => {
			if (builderMetadata ? builder?.isDirty() : builderSession?.dirty) {
				confirmation = 'window-close';
			} else {
				builderConnection?.confirmWindowClose();
			}
		}
	});
	return () => builderConnection?.dispose();
});

const closeBuilder = () => {
	builderSession = builder?.getSession() ?? builderSession;
	builderConnection?.close();
	builderMetadata = null;
	smallPreviews = {};
};

const pasteBuilder = (dirty: boolean) => {
	if (dirty) {
		confirmation = 'paste';
	} else {
		builderConnection?.paste();
	}
};

const confirmDiscard = () => {
	if (confirmation === 'paste') {
		builderConnection?.paste();
	} else if (confirmation === 'window-close') {
		builderConnection?.confirmWindowClose();
	}
	confirmation = null;
};

onMount(() =>
	connectVisualization(
		(frame) => {
			spectrum = Array.from(frame.fftNormalized);
			bands = Array.from(frame.bands);
			diagnostics = Array.from(frame.diagnostics);
			processorDetails = frame.processorDetails.map((details, index) => details ?? processorDetails[index] ?? null);
			if (frame.processorDetails[1]) {
				trebleSample = frame.trebleSample;
			}
			currentBpm = frame.bpm;
			currentBpmValue = frame.bpmValue;
			previewColors = frame.previewAvailable ? frame.preview : new Uint8Array();
			effectColors = frame.effectColors.map((color, index) => color ?? effectColors[index] ?? null);
			deviceColors = frame.deviceColors.map((color, index) => color ?? deviceColors[index] ?? null);
			spectralHistory = frame.spectralHistory;
			fftFullScale = frame.fftFullScale;
			audioStatus = `Peak ${frame.peak.toFixed(2)} \u00b7 RMS ${frame.rms.toFixed(2)} \u00b7 BPM ${frame.bpm === null ? '\u2014' : frame.bpm.toFixed(0)}`;
		},
		(error) => {
			audioStatus = error;
		}
	)
);
</script>

<svelte:head><title>Audio Light Streamer</title></svelte:head>

<main
	class="dashboard"
	inert={builderMetadata !== null || graphicsAvailable !== true || confirmation !== null || !!builderError || configurationPending}
>
	<div class="columns">
		<EffectsPanel
			{effectMetadata}
			{effectNames}
			{effectColors}
			{diagnostics}
			{processorDetails}
			{trebleSample}
			{currentBpm}
			{currentBpmValue}
			onOpen={() => builderConnection?.open()}
		/>
		<div class="center-panel">
			<AudioAnalysis {spectrum} {bands} {spectralHistory} {fftFullScale} {audioStatus} />
			<ManualColor
				{selectedDevices}
				{manualHue}
				{manualSaturation}
				{manualBrightness}
				onColor={(hue, saturation) => {
					manualHue = hue;
					manualSaturation = saturation;
					manualAction('color');
				}}
				onBrightness={(value) => {
					manualBrightness = value;
					manualAction('color');
				}}
				onHue={(value) => {
					manualHue = value;
					manualAction('color');
				}}
				onSaturation={(value) => {
					manualSaturation = value;
					manualAction('color');
				}}
				onAutomatic={() => manualAction('automatic')}
			/>
		</div>
		<DevicesPanel
			{sources}
			{devices}
			{selectedDevices}
			{deviceColors}
			{selectDevice}
			{deviceGradient}
			onSelectSource={(index) => sourceConnection?.select(index)}
			onSelectConfiguration={() => deviceConnection?.selectConfiguration()}
		/>
	</div>
</main>

{#if graphicsAvailable === false}
	<div class="modal-backdrop">
		<div class="modal" role="alert">
			<strong>WebGL is unavailable</strong>
			<p>
				This dashboard requires WebGL with floating-point textures. Audio processing and device communication continue while the graphics
				are unavailable.
			</p>
		</div>
	</div>
{/if}

{#if builderMetadata}
	<EffectBuilder
		bind:this={builder}
		blocked={confirmation !== null || !!builderError}
		{previewColors}
		initialSession={builderSession}
		{smallPreviews}
		onSmallPreviews={(items) => builderConnection?.smallPreviews(items)}
		metadata={builderMetadata}
		onChange={(value, selected, playlist) => builderConnection?.preview(value, selected, playlist)}
		onClose={closeBuilder}
		onCopy={(value) => builderConnection?.copy(value) ?? Promise.resolve(false)}
		onPaste={pasteBuilder}
	/>
{/if}
{#if confirmation}
	<div class="modal-backdrop">
		<div class="modal" role="alertdialog" aria-modal="true" aria-labelledby="confirm-title">
			<strong id="confirm-title">Discard changes?</strong>
			<p>Your current Effect Builder changes will be lost.</p>
			<div class="modal-actions">
				<button
					class="btn preset-tonal-surface"
					type="button"
					onclick={() => {
						confirmation = null;
					}}
				>
					<X size={13} /> Cancel
				</button><button class="btn preset-tonal-surface" type="button" onclick={confirmDiscard}><Check size={13} /> Discard</button>
			</div>
		</div>
	</div>
{/if}
{#if builderError}
	<div class="modal-backdrop">
		<div class="modal" role="alertdialog" aria-modal="true" aria-labelledby="error-title">
			<strong id="error-title">Error</strong>
			<p>{builderError}</p>
			<div class="modal-actions">
				<button
					class="btn preset-tonal-surface"
					type="button"
					onclick={() => {
						builderError = '';
					}}
				>
					Close
				</button>
			</div>
		</div>
	</div>
{/if}
