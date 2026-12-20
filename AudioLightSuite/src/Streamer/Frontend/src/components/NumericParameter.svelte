<script lang="ts">
import { Slider } from '@skeletonlabs/skeleton-svelte';
import { displayedDefault, type Effect, humanize, numericPresentation, type ParameterDefinition } from '../utils/EffectModel';

// -----------------------------------------------------------------------------

interface NumericParameterProp {
	name: string;
	definition: ParameterDefinition;
	effect: Effect;
	onNumber: (event: Event) => void;
	onValue: (value: number) => void;
}

// -----------------------------------------------------------------------------

let { name, definition, effect, onNumber, onValue }: NumericParameterProp = $props();
let presentation = $derived(numericPresentation(name));
let value = $derived(effect.parameters?.[name] ?? displayedDefault(name, definition, effect.parameters ?? {}));
let timeDisabled = $derived(
	name === 'hueCycleMs' &&
		(effect.parameters?.direction === 'stopped' ||
			effect.parameters?.direction === 'automatic' ||
			(effect.id === 'spectrum-color' && effect.parameters?.direction === undefined && effect.parameters?.hueCycleMs === undefined))
);
</script>

<div class="numeric">
	{#if presentation.unit === '%' && definition.min !== undefined && definition.max !== undefined && typeof value === 'number'}
		<Slider
			class="effect-slider"
			aria-label={[`${name === 'speed' ? 'Animation speed' : humanize(name)} slider`]}
			min={Math.ceil(definition.min * presentation.scale)}
			max={name === 'speed'
				? Math.min(definition.max * presentation.scale, Math.max(500, Math.ceil(value / 500) * 500))
				: Math.floor(definition.max * presentation.scale)}
			step={1}
			value={[
				Math.min(
					Math.floor(definition.max * presentation.scale),
					Math.max(Math.ceil(definition.min * presentation.scale), Math.round(value * presentation.scale))
				)
			]}
			onValueChange={(details) => onValue(Number((details.value[0] / presentation.scale).toFixed(3)))}
		>
			<Slider.Control
				><Slider.Track><Slider.Range /></Slider.Track><Slider.Thumb index={0}><Slider.HiddenInput /></Slider.Thumb></Slider.Control
			>
		</Slider>
	{/if}
	<input
		class="input"
		type="number"
		class:time-input={presentation.unit === 'ms'}
		disabled={timeDisabled}
		aria-label={name === 'speed'
			? 'Animation speed'
			: name === 'hueCycleMs'
				? 'Time per cycle'
				: humanize(name.replace(/Ms$|Seconds$/, ''))}
		required={!definition.automatic && name !== 'hueCycleMs'}
		step={presentation.unit === 'ms' ? 100 : 1}
		min={definition.min === undefined ? undefined : definition.min * presentation.scale}
		max={definition.max === undefined ? undefined : definition.max * presentation.scale}
		value={typeof value === 'number' ? Number((value * presentation.scale).toFixed(3)) : ''}
		placeholder={name === 'hueCycleMs' ? 'Default' : 'Auto'}
		onchange={(event) => onNumber(event)}
	>
	<span>{presentation.unit}</span>
</div>
