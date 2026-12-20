<script lang="ts">
import { Lightbulb } from '@lucide/svelte';
import { Slider } from '@skeletonlabs/skeleton-svelte';
import { manualPalette, rgbToHs } from '../utils/ManualPalette';

// -----------------------------------------------------------------------------

interface ManualColorProp {
	selectedDevices: number[];
	manualHue: number;
	manualSaturation: number;
	manualBrightness: number;
	onColor: (hue: number, saturation: number) => void;
	onBrightness: (value: number) => void;
	onHue: (value: number) => void;
	onSaturation: (value: number) => void;
	onAutomatic: () => void;
}

// -----------------------------------------------------------------------------

let {
	selectedDevices,
	manualHue,
	manualSaturation,
	manualBrightness,
	onColor,
	onBrightness,
	onHue,
	onSaturation,
	onAutomatic
}: ManualColorProp = $props();
</script>

<section aria-label="Manual color" class="manual-panel">
	<h2><Lightbulb size={14} /> Manual color</h2>
	<div class="manual-palette">
		{#each manualPalette.slice(0, 16) as color (color)}
			<button
				class="btn preset-tonal-surface"
				type="button"
				aria-label="Apply {color}"
				title={color}
				style:background={color}
				disabled={!selectedDevices.length}
				onclick={() => {
					const [hue, saturation] = rgbToHs(color);
					onColor(hue, saturation);
				}}
			></button>
		{/each}
	</div>
	<div class="manual-actions">
		<div class="manual-slider">
			<span>Brightness</span>
			<Slider
				class="manual-range"
				aria-label={['Brightness']}
				min={0}
				max={100}
				step={25}
				value={[manualBrightness]}
				disabled={!selectedDevices.length}
				onValueChange={(details) => {
					onBrightness(details.value[0]);
				}}
				><Slider.Control
					><Slider.Track><Slider.Range /></Slider.Track><Slider.Thumb index={0}><Slider.HiddenInput /></Slider.Thumb></Slider.Control
				></Slider
			>
			<span class="manual-value">{manualBrightness}%</span>
		</div>
		<button class="btn preset-tonal-surface" type="button" disabled={!selectedDevices.length} onclick={() => onAutomatic()}>
			Automatic
		</button>
	</div>
	<details class="manual-advanced">
		<summary>Advanced</summary>
		<div class="manual-slider">
			<span>Hue</span>
			<Slider
				class="manual-range"
				aria-label={['Hue']}
				min={0}
				max={359}
				value={[manualHue]}
				disabled={!selectedDevices.length}
				onValueChange={(details) => {
					onHue(details.value[0]);
				}}
				><Slider.Control
					><Slider.Track><Slider.Range /></Slider.Track><Slider.Thumb index={0}><Slider.HiddenInput /></Slider.Thumb></Slider.Control
				></Slider
			>
			<span class="manual-value">{manualHue}&#176;</span>
		</div>
		<div class="manual-slider">
			<span>Saturation</span>
			<Slider
				class="manual-range"
				aria-label={['Saturation']}
				min={0}
				max={100}
				value={[manualSaturation]}
				disabled={!selectedDevices.length}
				onValueChange={(details) => {
					onSaturation(details.value[0]);
				}}
				><Slider.Control
					><Slider.Track><Slider.Range /></Slider.Track><Slider.Thumb index={0}><Slider.HiddenInput /></Slider.Thumb></Slider.Control
				></Slider
			>
			<span class="manual-value">{manualSaturation}%</span>
		</div>
	</details>
</section>
