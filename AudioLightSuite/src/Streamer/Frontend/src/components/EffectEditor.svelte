<script lang="ts">
import { ArrowDown, ArrowUp, Trash2 } from '@lucide/svelte';
import { type Effect, type EffectMetadata, humanize } from '../utils/EffectModel';
import EffectOutputBadges from './EffectOutputBadges.svelte';
import EffectParameters from './EffectParameters.svelte';

// -----------------------------------------------------------------------------

interface EffectEditorProp {
	effect: Effect;
	stack: Effect[];
	stackIndex: number;
	effectIndex: number;
	metadata: EffectMetadata;
	updateStacks: (change: (value: Effect[][]) => void) => void;
	observePreview: (node: HTMLElement, position: string) => { update: (position: string) => void; destroy: () => void };
	stripStyle: (key: string) => string;
	previewKey: (stackIndex: number, effectIndex: number, effect: Effect) => string;
	setParameter: (stackIndex: number, effectIndex: number, name: string, value: unknown) => void;
	setNumber: (event: Event, stackIndex: number, effectIndex: number, name: string) => void;
	getColors: (effect: Effect, name: string, defaultValue: unknown) => string[];
	setColor: (stackIndex: number, effectIndex: number, name: string, colors: string[], single: boolean) => void;
}

// -----------------------------------------------------------------------------

let {
	effect,
	stack,
	stackIndex,
	effectIndex,
	metadata,
	updateStacks,
	observePreview,
	stripStyle,
	previewKey,
	setParameter,
	setNumber,
	getColors,
	setColor
}: EffectEditorProp = $props();
</script>

<div class="effect" use:observePreview={`${stackIndex}:${effectIndex}`}>
	<div class="heading">
		<span class="effect-title"><strong>{humanize(effect.id)}</strong><EffectOutputBadges {effect} {metadata} /></span>
		<div class="actions">
			<button
				class="btn preset-tonal-surface"
				type="button"
				aria-label="Move effect up"
				disabled={effectIndex === 0}
				onclick={() =>
					updateStacks((next) => {
						const items = next[stackIndex];
						[items[effectIndex - 1], items[effectIndex]] = [items[effectIndex], items[effectIndex - 1]];
					})}
			>
				<ArrowUp size={13} />
			</button><button
				class="btn preset-tonal-surface"
				type="button"
				aria-label="Move effect down"
				disabled={effectIndex === stack.length - 1}
				onclick={() =>
					updateStacks((next) => {
						const items = next[stackIndex];
						[items[effectIndex + 1], items[effectIndex]] = [items[effectIndex], items[effectIndex + 1]];
					})}
			>
				<ArrowDown size={13} />
			</button><button
				type="button"
				aria-label="Remove effect"
				class="btn preset-tonal-surface delete-button"
				onclick={() => updateStacks((next) => next[stackIndex].splice(effectIndex, 1))}
			>
				<Trash2 size={13} />
			</button>
		</div>
	</div>
	<div
		class="small-preview effect-preview"
		role="img"
		aria-label="{humanize(effect.id)} preview"
		style={stripStyle(previewKey(stackIndex, effectIndex, effect))}
	></div>
	<EffectParameters {effect} {stackIndex} {effectIndex} {metadata} {setParameter} {setNumber} {getColors} {setColor} />
</div>
