<script lang="ts">
import { WandSparkles } from '@lucide/svelte';
import type { EffectMetadata } from '../utils/EffectModel';
import EffectCards from './graphics/EffectCards.svelte';

// -----------------------------------------------------------------------------

interface EffectsPanelProp {
	effectMetadata: EffectMetadata;
	effectNames: string[];
	effectColors: (Uint8Array | null)[];
	diagnostics: number[];
	processorDetails: (Float32Array | null)[];
	trebleSample: bigint;
	currentBpm: number | null;
	currentBpmValue: number;
	onOpen: () => void;
}

// -----------------------------------------------------------------------------

let {
	effectMetadata,
	effectNames,
	effectColors,
	diagnostics,
	processorDetails,
	trebleSample,
	currentBpm,
	currentBpmValue,
	onOpen
}: EffectsPanelProp = $props();
</script>

<section aria-label="Effects" class="effects-panel">
	<h2><WandSparkles size={14} /> Effects</h2>
	<EffectCards
		metadata={effectMetadata}
		names={effectNames}
		colors={effectColors}
		{diagnostics}
		{processorDetails}
		{trebleSample}
		bpm={currentBpm}
		bpmValue={currentBpmValue}
	/>
	<button type="button" class="btn preset-tonal-surface builder-button" onclick={onOpen}>Open Effect Builder</button>
</section>
