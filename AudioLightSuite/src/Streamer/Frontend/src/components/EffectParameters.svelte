<script lang="ts">
import { Portal, Switch, Tooltip } from '@skeletonlabs/skeleton-svelte';
import type { Effect, EffectMetadata } from '../utils/EffectModel';
import { humanize } from '../utils/EffectModel';
import BuilderSelect from './BuilderSelect.svelte';
import ColorParameter from './ColorParameter.svelte';
import NumericParameter from './NumericParameter.svelte';

// -----------------------------------------------------------------------------

interface EffectParametersProp {
	effect: Effect;
	stackIndex: number;
	effectIndex: number;
	metadata: EffectMetadata;
	setParameter: (stackIndex: number, effectIndex: number, name: string, value: unknown) => void;
	setNumber: (event: Event, stackIndex: number, effectIndex: number, name: string) => void;
	getColors: (effect: Effect, name: string, defaultValue: unknown) => string[];
	setColor: (stackIndex: number, effectIndex: number, name: string, colors: string[], single: boolean) => void;
}

// -----------------------------------------------------------------------------

let { effect, stackIndex, effectIndex, metadata, setParameter, setNumber, getColors, setColor }: EffectParametersProp = $props();
const parameterHelp: Record<string, string> = {
	speed: '100% is normal animation speed.',
	cycleMs: 'Time for a complete motion cycle. Zero keeps the time-driven motion static.',
	paletteCycleMs: 'Time for a complete palette cycle. Zero keeps the palette static.',
	twinkleIntervalMs: 'Approximate average time between twinkles per star. Zero freezes the time-driven pattern.',
	flickerIntervalMs: 'Approximate average time between flicker changes. Zero freezes the time-driven pattern.',
	eventsPerMinute: 'The average number of randomly timed events in one minute.',
	brightenTimeSeconds: 'Time taken to brighten from minimum to maximum.',
	dimTimeSeconds: 'Time taken to dim from maximum to minimum.',
	colorCycleSeconds: 'Time for one complete color cycle.',
	solid: 'Choose smooth gradients or solid color bars across the strip.',
	mirror: 'Reverse the effect across the strip.',
	transitionMs: 'Time spent fading between color positions. Zero switches immediately.',
	hueCycleMs: 'Time for one complete hue cycle in a fixed direction.',
	movementCyclesPerMinute: 'How many times the colors travel the length of the strip per minute.',
	headWidth: 'Width of the bright head as a percentage of the strip length.',
	tailLength: 'Length of the fading tail as a percentage of the strip length.',
	gapWidth: 'Percentage of each repeating gap occupied by the dark portion.',
	gapSpacing: 'Controls how many gaps repeat along the strip.',
	rainbowCycles: 'Number of rainbow repetitions across the strip.'
};
</script>

{#each Object.entries(metadata[effect.id] ?? {}).filter(
	([name]) => name !== '$outputs' && (name !== 'color' || !metadata[effect.id]?.palette)
) as [name, definition]}
	<div class="parameter">
		<div class="parameter-label">
			<span
				>{name === 'palette' && metadata[effect.id]?.color
					? 'Colors'
					: name === 'speed'
						? 'Animation speed'
						: name === 'hueCycleMs'
							? 'Time per cycle'
							: humanize(name.replace(/Ms$|Seconds$/, ''))}</span
			>
			{#if parameterHelp[name]}
				<Tooltip positioning={{ placement: 'top' }}>
					<Tooltip.Trigger class="parameter-help" type="button" aria-label="Help for {humanize(name)}">?</Tooltip.Trigger>
					<Portal>
						<Tooltip.Positioner class="builder-tooltip-positioner">
							<Tooltip.Content class="builder-tooltip">
								{name === 'colorCycleSeconds' && ['palette-crossfade', 'band-crossfade'].includes(effect.id)
									? 'Time each color arrangement stays in place before transitioning.'
									: parameterHelp[name]}
							</Tooltip.Content>
						</Tooltip.Positioner>
					</Portal>
				</Tooltip>
			{/if}
		</div>
		<div>
			{#if definition.type === 'number'}
				<NumericParameter
					{name}
					{definition}
					{effect}
					onNumber={(event) => setNumber(event, stackIndex, effectIndex, name)}
					onValue={(value) => setParameter(stackIndex, effectIndex, name, value)}
				/>
			{:else if definition.type === 'boolean'}
				<Switch
					class="parameter-switch"
					checked={effect.parameters?.[name] === true || (effect.parameters?.[name] === undefined && definition.default === true)}
					onCheckedChange={(details) => setParameter(stackIndex, effectIndex, name, details.checked)}
				>
					<Switch.Control><Switch.Thumb /></Switch.Control>
					<Switch.HiddenInput aria-label={humanize(name)} />
				</Switch>
			{:else if definition.type === 'direction'}
				<BuilderSelect
					label="Direction"
					value={String(
						effect.parameters?.[name] ??
							(effect.id === 'spectrum-color' && effect.parameters?.hueCycleMs !== undefined ? 'forward' : definition.default)
					)}
					options={[
						...(effect.id === 'spectrum-color' ? [{ value: 'automatic', label: 'Automatic' }] : []),
						{ value: 'forward', label: 'Forward' },
						{ value: 'reverse', label: 'Reverse' },
						...(['spectrum-color', 'band-spectrum'].includes(effect.id) ? [{ value: 'stopped', label: 'Stopped' }] : [])
					]}
					onChange={(value) => setParameter(stackIndex, effectIndex, name, value)}
				/>
			{:else}
				{@const colorDefinition = name === 'palette' && metadata[effect.id]?.color ? metadata[effect.id].color : definition}
				{@const colors = getColors(
					effect,
					name === 'palette' && effect.parameters?.color ? 'color' : name,
					colorDefinition.knownDefault ? colorDefinition.default : undefined
				)}
				{@const single =
					definition.type === 'color' || (name === 'palette' && ['breathing-light', 'breathing-gradient'].includes(effect.id))}
				<ColorParameter {effect} {name} {colors} {single} onChange={(colors) => setColor(stackIndex, effectIndex, name, colors, single)} />
			{/if}
		</div>
	</div>
{/each}
