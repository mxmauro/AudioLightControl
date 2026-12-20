<script lang="ts">
import './EffectCards.css';
import { onMount } from 'svelte';
import { type EffectMetadata, effectIdForName, humanize } from '../../utils/EffectModel';
import EffectOutputBadges from '../EffectOutputBadges.svelte';

// -----------------------------------------------------------------------------

const spectrumLabels = [
	'Sub kick',
	'Kick bass',
	'Mid body',
	'Hi-hat',
	'Power',
	'Mid power',
	'Sub valid',
	'Sub decay',
	'Bass valid',
	'Bass decay',
	'Base red',
	'Base green',
	'Base blue',
	'Hue',
	'Speed',
	'Value',
	'White',
	'Spark source',
	'Spark smooth',
	'Onset',
	'Spark input',
	'Spark',
	'Twinkle',
	'Master'
];
const trebleLabels = [
	'Reason',
	'Hat',
	'Cymbal',
	'Flash',
	'Voice',
	'Snare',
	'Guitar',
	'Flatness',
	'High / mid',
	'Gate',
	'Signal',
	'Latency ms',
	'Look-ahead ms',
	'Calculation ms'
];

// -----------------------------------------------------------------------------

interface EffectCardsProp {
	metadata: EffectMetadata;
	names: string[];
	colors: (Uint8Array | null)[];
	diagnostics: number[];
	bpm: number | null;
	bpmValue: number;
	processorDetails: (Float32Array | null)[];
	trebleSample: bigint;
}

// -----------------------------------------------------------------------------

let { metadata, names, colors, diagnostics, bpm, bpmValue, processorDetails, trebleSample }: EffectCardsProp = $props();
let surface: HTMLDivElement;
let canvas: HTMLCanvasElement;
let error = $state(false);

// -----------------------------------------------------------------------------

// Prefer a configured effect preview when the processor has a matching effect.
const configuredPreviewIndex = (name: string, fallback: number) => {
	const effectId = effectIdForName(name);
	const configured = effectId !== name ? names.indexOf(effectId) : -1;

	return configured >= 0 ? configured : fallback;
};

onMount(() => {
	let gl: WebGLRenderingContext | null = canvas.getContext('webgl', { alpha: true });
	let animation = 0;
	const lost = (event: Event) => {
		event.preventDefault();
		error = true;
	};
	const restored = () => {
		gl = canvas.getContext('webgl', { alpha: true });
		error = !gl;
	};
	const render = () => {
		if (gl && !gl.isContextLost()) {
			const bounds = canvas.getBoundingClientRect();
			const ratio = devicePixelRatio;
			const width = Math.max(1, Math.round(bounds.width * ratio));
			const height = Math.max(1, Math.round(bounds.height * ratio));

			if (canvas.width !== width || canvas.height !== height) {
				canvas.width = width;
				canvas.height = height;
			}
			gl.viewport(0, 0, width, height);
			gl.disable(gl.SCISSOR_TEST);
			gl.clearColor(0, 0, 0, 0);
			gl.clear(gl.COLOR_BUFFER_BIT);
			gl.enable(gl.SCISSOR_TEST);
			// Draw all preview strips on one canvas, clipping each LED to its card's position.
			surface.querySelectorAll<HTMLElement>('[data-effect-index]').forEach((slot) => {
				const index = Number(slot.dataset.effectIndex);
				const values = colors[index];

				if (values?.length !== 72 || !gl) {
					return;
				}
				const rect = slot.getBoundingClientRect();
				const top = Math.max(0, Math.floor((rect.top - bounds.top) * ratio));
				const bottom = Math.min(height, Math.ceil((rect.bottom - bounds.top) * ratio));

				if (top >= bottom) {
					return;
				}
				for (let pixel = 0; pixel < 24; pixel++) {
					const left = Math.max(0, Math.floor((rect.left - bounds.left + (rect.width * pixel) / 24) * ratio));
					const right = Math.min(width, Math.ceil((rect.left - bounds.left + (rect.width * (pixel + 1)) / 24) * ratio));

					if (right <= left) {
						continue;
					}
					gl.scissor(left, height - bottom, right - left, bottom - top);
					gl.clearColor(values[pixel * 3] / 255, values[pixel * 3 + 1] / 255, values[pixel * 3 + 2] / 255, 1);
					gl.clear(gl.COLOR_BUFFER_BIT);
				}
			});
			gl.disable(gl.SCISSOR_TEST);
		}
		animation = requestAnimationFrame(render);
	};

	canvas.addEventListener('webglcontextlost', lost);
	canvas.addEventListener('webglcontextrestored', restored);
	error = !gl;
	animation = requestAnimationFrame(render);
	return () => {
		cancelAnimationFrame(animation);
		canvas.removeEventListener('webglcontextlost', lost);
		canvas.removeEventListener('webglcontextrestored', restored);
	};
});
</script>

<div class="effect-cards surface" bind:this={surface}>
	<div class="scroll">
		{#each names as name, index (name)}
			{#if index < 3 || !['spectrum-color', 'band-spectrum', 'treble-strobe'].includes(name)}
				<article>
					<div class="effect-card-heading">
						<strong>{humanize(name)}</strong>
						<EffectOutputBadges effect={{ id: effectIdForName(name) }} {metadata} />
					</div>
					{#if name === 'SpectrumColor' && processorDetails[0]}
						<div class="metrics">
							{#each spectrumLabels as label, metric (label)}
								<span
									>{label}:
									{metric === 5 ? (processorDetails[0]?.[metric] ? 'yes' : 'no') : (processorDetails[0]?.[metric] ?? 0).toFixed(3)}</span
								>
							{/each}
						</div>
					{:else if name === 'TrebleStrobe' && processorDetails[1]}
						<p>
							Event: {trebleSample.toString()} &#183;
							{['None', 'Below threshold', 'Cooldown', 'Accepted'][processorDetails[1]?.[0] ?? 0] ?? 'Unknown'}
						</p>
						<div class="metrics">
							{#each trebleLabels.slice(1) as label, metric (label)}
								<span>{label}: {(processorDetails[1]?.[metric + 1] ?? 0).toFixed(metric >= 8 && metric <= 9 ? 5 : 2)}</span>
							{/each}
						</div>
					{:else if name === 'frequency-dominance'}
						<p>
							Selected: {['Low', 'Mid', 'High'][diagnostics.slice(0, 3).indexOf(Math.max(...diagnostics.slice(0, 3)))] ?? 'Low'} &#183;
							{Math.max(...diagnostics.slice(0, 3), 0).toFixed(3)}
						</p>
					{:else if name === 'beat-step-color-sequencer'}
						<p>State: {(diagnostics[7] ?? 0) > 0 ? 'fired' : 'waiting'} &#183; onset {(diagnostics[3] ?? 0).toFixed(3)}</p>
						<p>Event: {(diagnostics[7] ?? 0) > 0 ? 'new threshold crossing' : 'no new crossing'}</p>
					{:else if name === 'beat-sparks'}
						<p>State: {(diagnostics[3] ?? 0) > 0.35 ? 'active' : 'waiting'} &#183; onset {(diagnostics[3] ?? 0).toFixed(3)}</p>
						<p>Event: {(diagnostics[3] ?? 0) > 0.35 ? 'above spark threshold' : 'below spark threshold'}</p>
					{:else if name === 'rhythm-gate'}
						<p>Current: {bpmValue.toFixed(1)} BPM &#183; confidence {(diagnostics[4] ?? 0).toFixed(2)}</p>
						<p>Realtime: {(diagnostics[5] ?? 0).toFixed(1)} BPM &#183; confidence {(diagnostics[6] ?? 0).toFixed(2)}</p>
						<p>State: {bpm === null ? 'fallback' : 'locked'}</p>
					{:else if [
						'musical-tension',
						'elastic-progress-bar',
						'beat-triggered-color-sweep',
						'color-wipe',
						'frequency-color-flow'
					].includes(name)}
						<p>Energy: {(((diagnostics[0] ?? 0) + (diagnostics[1] ?? 0) + (diagnostics[2] ?? 0)) / 3).toFixed(3)}</p>
						<p>
							Bands: low {(diagnostics[0] ?? 0).toFixed(3)} &#183; mid {(diagnostics[1] ?? 0).toFixed(3)} &#183; high
							{(diagnostics[2] ?? 0).toFixed(3)}
						</p>
					{/if}
					<div class="strip" data-effect-index={configuredPreviewIndex(name, index)} role="img" aria-label="{humanize(name)} preview"></div>
				</article>
			{/if}
		{:else}
			<p>Waiting for effects</p>
		{/each}
	</div>
	<canvas bind:this={canvas} aria-hidden="true"></canvas>
	{#if error}
		<p class="error" role="alert">WebGL effect previews are unavailable.</p>
	{/if}
</div>
