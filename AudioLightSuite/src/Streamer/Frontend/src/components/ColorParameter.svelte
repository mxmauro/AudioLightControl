<script lang="ts">
import { CirclePlus, X } from '@lucide/svelte';
import { type Effect, humanize } from '../utils/EffectModel';

// -----------------------------------------------------------------------------

interface ColorParameterProp {
	effect: Effect;
	name: string;
	colors: string[];
	single: boolean;
	onChange: (colors: string[]) => void;
}

// -----------------------------------------------------------------------------

let { effect, name, colors, single, onChange }: ColorParameterProp = $props();
</script>

<div class="color-parameter">
	<div class="colors">
		{#each colors as color, colorIndex}
			<span class="chip preset-tonal-surface color-chip"
				><label class="color-picker"
					><input
						type="color"
						value={color}
						aria-label="{humanize(name)} {colorIndex + 1}"
						onchange={(event) => {
							const next = colors.slice();

							next[colorIndex] = event.currentTarget.value;
							onChange(next);
						}}
					><span>{color.toUpperCase()}</span></label
				>{#if colors.length > 1}
					<button
						class="btn preset-tonal-surface"
						type="button"
						aria-label="Remove color"
						onclick={() => onChange(colors.filter((_, index) => index !== colorIndex))}
					>
						<X size={11} />
					</button>
				{/if}</span
			>
		{/each}{#if !single || colors.length === 0}
			<button class="btn preset-tonal-surface" type="button" onclick={() => onChange([...colors, '#ffffff'])}>
				<CirclePlus size={13} /> Add
			</button>
		{/if}
	</div>
	{#if effect.parameters && (Object.hasOwn(effect.parameters, name) || (name === 'palette' && Object.hasOwn(effect.parameters, 'color')))}
		<button class="btn preset-tonal-surface" type="button" onclick={() => onChange([])}>Reset</button>
	{/if}
</div>
