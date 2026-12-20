<script lang="ts">
import { ArrowDown, ArrowUp, ChevronDown, CirclePlus, Trash2 } from '@lucide/svelte';
import { Listbox, Popover, useListCollection } from '@skeletonlabs/skeleton-svelte';
import { type Effect, type EffectMetadata, humanize, type LightingDraft } from '../utils/EffectModel';
import EffectEditor from './EffectEditor.svelte';
import EffectOutputBadges from './EffectOutputBadges.svelte';
import RotationControls from './RotationControls.svelte';

// -----------------------------------------------------------------------------

interface StackEditorProp {
	stacks: Effect[][];
	selected: number;
	selectedEffect: string;
	selectorOpen: number | null;
	metadata: EffectMetadata;
	current: LightingDraft;
	playlist: boolean;
	onChange: (draft: LightingDraft, selected: number, playlist: boolean) => void;
	updateStacks: (change: (value: Effect[][]) => void) => void;
	selectStack: (index: number) => void;
	observePreview: (node: HTMLElement, position: string) => { update: (position: string) => void; destroy: () => void };
	stripStyle: (key: string) => string;
	previewKey: (stackIndex: number, effectIndex: number, effect: Effect) => string;
	setParameter: (stackIndex: number, effectIndex: number, name: string, value: unknown) => void;
	setNumber: (event: Event, stackIndex: number, effectIndex: number, name: string) => void;
	getColors: (effect: Effect, name: string, defaultValue: unknown) => string[];
	setColor: (stackIndex: number, effectIndex: number, name: string, colors: string[], single: boolean) => void;
	setDuration: (event: Event, name: 'minDurationMs' | 'maxDurationMs') => void;
}

// -----------------------------------------------------------------------------

let {
	stacks,
	selected = $bindable(),
	selectedEffect = $bindable(),
	selectorOpen = $bindable(),
	metadata,
	current,
	playlist,
	onChange,
	updateStacks,
	selectStack,
	observePreview,
	stripStyle,
	previewKey,
	setParameter,
	setNumber,
	getColors,
	setColor,
	setDuration
}: StackEditorProp = $props();
let effectOptions = $derived(Object.keys(metadata).map((id) => ({ value: id, label: humanize(id) })));
let effectCollection = $derived(useListCollection({ items: effectOptions }));
</script>

<section class="panel editor">
	<div class="heading"><h2>Effect stacks</h2></div>
	{#each stacks as stack, stackIndex}
		<div
			class:selected={selected === stackIndex}
			class="stack"
			onpointerdowncapture={() => selectStack(stackIndex)}
			onfocusin={() => selectStack(stackIndex)}
		>
			<div class="heading">
				<button
					class="btn preset-tonal-surface"
					type="button"
					onclick={() => {
						selected = stackIndex;
						onChange(current, selected, playlist);
					}}
				>
					Stack {stackIndex + 1}
				</button>
				<div class="actions">
					<button
						class="btn preset-tonal-surface"
						type="button"
						aria-label="Move stack up"
						disabled={stackIndex === 0}
						onclick={() => {
							selected = stackIndex - 1;
							updateStacks((next) => {
								[next[stackIndex - 1], next[stackIndex]] = [next[stackIndex], next[stackIndex - 1]];
							});
						}}
					>
						<ArrowUp size={13} />
					</button><button
						class="btn preset-tonal-surface"
						type="button"
						aria-label="Move stack down"
						disabled={stackIndex === stacks.length - 1}
						onclick={() => {
							selected = stackIndex + 1;
							updateStacks((next) => {
								[next[stackIndex + 1], next[stackIndex]] = [next[stackIndex], next[stackIndex + 1]];
							});
						}}
					>
						<ArrowDown size={13} />
					</button><button
						type="button"
						aria-label="Remove stack"
						class="btn preset-tonal-surface delete-button"
						onclick={() => {
							selected = Math.max(0, Math.min(selected, stacks.length - 2));
							updateStacks((next) => next.splice(stackIndex, 1));
						}}
					>
						<Trash2 size={13} />
					</button>
				</div>
			</div>
			{#each stack as effect, effectIndex}
				<EffectEditor
					{effect}
					{stack}
					{stackIndex}
					{effectIndex}
					{metadata}
					{updateStacks}
					{observePreview}
					{stripStyle}
					{previewKey}
					{setParameter}
					{setNumber}
					{getColors}
					{setColor}
				/>
			{/each}
			<div class="add-effect">
				<Popover
					open={selectorOpen === stackIndex}
					positioning={{ placement: 'bottom-start', sameWidth: true, gutter: 2 }}
					onOpenChange={(details) => (selectorOpen = details.open ? stackIndex : null)}
				>
					<Popover.Trigger class="btn preset-tonal-surface effect-selector" aria-label="Effect type">
						<span>{effectOptions.find((item) => item.value === selectedEffect)?.label ?? 'Choose an effect'}</span>
						<ChevronDown size={18} />
					</Popover.Trigger>
					<Popover.Positioner class="effect-options-positioner">
						<Popover.Content class="effect-options">
							<Listbox
								collection={effectCollection}
								value={selectedEffect ? [selectedEffect] : []}
								onSelect={(details) => {
									selectedEffect = details.value;
									selectorOpen = null;
								}}
							>
								<Listbox.Content aria-label="Effect type">
									{#each effectOptions as item (item.value)}
										<Listbox.Item
											{item}
											onclick={() => {
												if (item.value === selectedEffect) {
													selectorOpen = null;
												}
											}}
										>
											<span class="effect-option-label"
												><Listbox.ItemText>{item.label}</Listbox.ItemText><EffectOutputBadges
													effect={{ id: item.value }}
													{metadata}
													potential
												/></span
											>
											<span class="small-preview option-preview" aria-hidden="true" style={stripStyle(`default:${item.value}`)}></span>
										</Listbox.Item>
									{/each}
								</Listbox.Content>
							</Listbox>
						</Popover.Content>
					</Popover.Positioner>
				</Popover><button
					class="btn preset-tonal-surface"
					type="button"
					disabled={!selectedEffect}
					onclick={() => updateStacks((next) => next[stackIndex].push({ id: selectedEffect }))}
				>
					<CirclePlus size={13} /> Effect
				</button>
			</div>
		</div>
	{/each}
	<button
		class="btn preset-tonal-surface"
		type="button"
		onclick={() => {
			selected = stacks.length;
			updateStacks((next) => next.push([]));
		}}
	>
		<CirclePlus size={13} /> Stack
	</button>
	{#if stacks.length > 1 && current.rotation}
		<RotationControls rotation={current.rotation} onDuration={setDuration} />
	{/if}
</section>
