<script lang="ts">
import './EffectBuilder.css';
import { ArrowLeft, Check, X } from '@lucide/svelte';
import { onMount, untrack } from 'svelte';
import BuilderJson from '../components/BuilderJson.svelte';
import BuilderPreview from '../components/BuilderPreview.svelte';
import StackEditor from '../components/StackEditor.svelte';
import {
	composeDraft,
	createEmptyDraft,
	type Effect,
	type EffectBuilderSession,
	type EffectMetadata,
	type EffectPreviewRequest,
	type LightingDraft,
	normalizeStacks,
	numericPresentation
} from '../utils/EffectModel';

// -----------------------------------------------------------------------------

interface EffectBuilderProp {
	metadata: EffectMetadata;
	blocked?: boolean;
	previewColors: Uint8Array;
	initialSession?: EffectBuilderSession | null;
	smallPreviews: Record<string, number[]>;
	onSmallPreviews: (items: EffectPreviewRequest[]) => void;
	onChange: (draft: LightingDraft, selected: number, playlist: boolean) => void;
	onClose: () => void;
	onCopy: (draft: LightingDraft) => Promise<boolean>;
	onPaste: (dirty: boolean) => void;
}

// -----------------------------------------------------------------------------

let {
	metadata,
	blocked = false,
	previewColors,
	initialSession = null,
	smallPreviews,
	onSmallPreviews,
	onChange,
	onClose,
	onCopy,
	onPaste
}: EffectBuilderProp = $props();

const startingSession = untrack(() => initialSession);

let draft: LightingDraft = $state.raw(startingSession ? structuredClone(startingSession.draft) : createEmptyDraft());
let stacks: Effect[][] = $state.raw(startingSession ? structuredClone(startingSession.stacks) : [[]]);
let selected = $state(startingSession?.selected ?? 0);
let selectedEffect = $state(startingSession?.selectedEffect ?? '');
let selectorOpen = $state<number | null>(null);
let visiblePreviews: string[] = $state.raw([]);
let playlist = $state(startingSession?.playlist ?? false);
let clean = $state(startingSession?.clean ?? JSON.stringify({ draft: createEmptyDraft(), emptyStack: true }));
let confirmNew = $state(false);
let current = $derived(composeDraft(draft, stacks, metadata));
let signature = $derived(JSON.stringify({ draft: current, emptyStack: stacks.length === 1 && stacks[0].length === 0 }));
let dirty = $derived(signature !== clean);

onMount(() => {
	onChange(current, selected, playlist);
});

// Request thumbnails only for visible effects and the open selector.
$effect(() => {
	const items: EffectPreviewRequest[] = [];

	if (selectorOpen !== null) {
		for (const id of Object.keys(metadata)) {
			items.push({ key: `default:${id}`, effect: { id } });
		}
	}
	for (let stackIndex = 0; stackIndex < stacks.length; stackIndex++) {
		for (let effectIndex = 0; effectIndex < stacks[stackIndex].length; effectIndex++) {
			const effect = stacks[stackIndex][effectIndex];
			const key = previewKey(stackIndex, effectIndex, effect);

			if (visiblePreviews.includes(`${stackIndex}:${effectIndex}`)) {
				items.push({ key, effect });
			}
		}
	}
	onSmallPreviews(items.slice(0, 128));
});

// -----------------------------------------------------------------------------

const previewKey = (stackIndex: number, effectIndex: number, effect: Effect) =>
	`effect:${stackIndex}:${effectIndex}:${JSON.stringify(effect)}`;

const observePreview = (node: HTMLElement, position: string) => {
	let current = position;
	let visible = false;
	const setVisible = (value: boolean) => {
		visible = value;
		visiblePreviews = value ? [...new Set([...visiblePreviews, current])] : visiblePreviews.filter((item) => item !== current);
	};
	const observer = new IntersectionObserver(([entry]) => setVisible(entry.isIntersecting));

	observer.observe(node);
	// Keep visibility associated with the current position when a keyed node is reused.
	return {
		update: (next: string) => {
			if (next !== current) {
				const wasVisible = visible;

				if (wasVisible) {
					setVisible(false);
				}
				current = next;
				if (wasVisible) {
					setVisible(true);
				}
			}
		},
		destroy: () => {
			observer.disconnect();
			setVisible(false);
		}
	};
};

const stripStyle = (key: string) => {
	const colors = smallPreviews[key];

	if (colors?.length !== 72) {
		return '';
	}
	return `background: linear-gradient(to right, ${Array.from({ length: 24 }, (_, i) => {
		const color = `rgb(${colors[i * 3]} ${colors[i * 3 + 1]} ${colors[i * 3 + 2]})`;

		return `${color} ${(i * 100) / 24}% ${((i + 1) * 100) / 24}%`;
	}).join(',')})`;
};

const updateStacks = (change: (value: Effect[][]) => void) => {
	const next = structuredClone(stacks);

	change(next);
	stacks = next;
	onChange(composeDraft(draft, next, metadata), selected, playlist);
};

const selectStack = (index: number) => {
	if (selected !== index) {
		selected = index;
		onChange(current, selected, playlist);
	}
};

const reset = () => {
	draft = createEmptyDraft();
	stacks = [[]];
	selected = 0;
	selectedEffect = '';
	clean = JSON.stringify({ draft: createEmptyDraft(), emptyStack: true });
	confirmNew = false;
	onChange(draft, selected, playlist);
};

export function isDirty() {
	return dirty;
}

export function getSession(): EffectBuilderSession {
	return { draft: structuredClone(draft), stacks: structuredClone(stacks), selected, selectedEffect, playlist, clean, dirty };
}

export function loadDraft(value: LightingDraft) {
	const next = structuredClone(value);
	const parsedStacks = normalizeStacks(next.effects, metadata);
	const nextStacks = parsedStacks.length ? parsedStacks : [[]];

	draft = next;
	stacks = nextStacks;
	selected = 0;
	const normalized = composeDraft(next, nextStacks, metadata);

	clean = JSON.stringify({ draft: normalized, emptyStack: nextStacks.length === 1 && nextStacks[0].length === 0 });
	onChange(normalized, selected, playlist);
}

const setDuration = (event: Event, name: 'minDurationMs' | 'maxDurationMs') => {
	const input = event.currentTarget as HTMLInputElement;
	const value = Number(input.value);
	const rotation = current.rotation;

	if (
		!rotation ||
		input.validity.badInput ||
		input.validity.valueMissing ||
		input.validity.rangeUnderflow ||
		input.validity.rangeOverflow ||
		!Number.isInteger(value) ||
		(name === 'minDurationMs' && value > (rotation.maxDurationMs ?? 60000)) ||
		(name === 'maxDurationMs' && value < (rotation.minDurationMs ?? 30000))
	) {
		input.setCustomValidity('Minimum duration must not exceed maximum duration.');
		input.reportValidity();
		input.setCustomValidity('');
		input.value = String(rotation?.[name] ?? '');
		return;
	}
	draft = { ...current, rotation: { ...rotation, [name]: value } };
	onChange(composeDraft(draft, stacks, metadata), selected, playlist);
};

const setParameter = (stackIndex: number, effectIndex: number, name: string, value: unknown) => {
	updateStacks((next) => {
		const effect = next[stackIndex][effectIndex];

		effect.parameters ??= {};
		if (value === undefined) {
			delete effect.parameters[name];
		} else {
			effect.parameters[name] = value;
		}
		if (Object.keys(effect.parameters).length === 0) {
			delete effect.parameters;
		}
	});
};

const setNumber = (event: Event, stackIndex: number, effectIndex: number, name: string) => {
	const input = event.currentTarget as HTMLInputElement;

	if (
		input.validity.badInput ||
		input.validity.valueMissing ||
		input.validity.rangeUnderflow ||
		input.validity.rangeOverflow ||
		(['transitionMs', 'cycleMs', 'paletteCycleMs', 'twinkleIntervalMs', 'flickerIntervalMs'].includes(name) && input.validity.stepMismatch)
	) {
		input.reportValidity();
		return;
	}
	const empty = input.value === '';
	const definition = metadata[stacks[stackIndex][effectIndex].id]?.[name];
	const defaultValue = definition?.default;
	const presentation = numericPresentation(name);
	const number = Number(input.value);
	const wholePercent = presentation.unit === '%' && definition?.min !== undefined && definition.max !== undefined;
	const adjusted = wholePercent
		? Math.min(
				Math.floor((definition?.max ?? 0) * presentation.scale),
				Math.max(Math.ceil((definition?.min ?? 0) * presentation.scale), Math.round(number))
			)
		: number;

	if (!empty && wholePercent) {
		input.value = String(adjusted);
	}
	setParameter(stackIndex, effectIndex, name, empty ? undefined : Number((adjusted / presentation.scale).toFixed(3)));
	if (empty && name === 'hueCycleMs' && typeof defaultValue === 'number') {
		input.value = String(defaultValue);
	}
};

const getColors = (effect: Effect, name: string, defaultValue: unknown): string[] => {
	const value = effect.parameters?.[name] ?? defaultValue;

	if (typeof value === 'string') {
		return [value];
	}
	return Array.isArray(value) && value.every((item) => typeof item === 'string') ? value : [];
};

const setColor = (stackIndex: number, effectIndex: number, name: string, colors: string[], single: boolean) => {
	updateStacks((next) => {
		const effect = next[stackIndex][effectIndex];
		const definitions = metadata[effect.id] ?? {};
		const merged = name === 'palette' && !!definitions.color;
		const colorDefinition = merged ? definitions.color : definitions[name];
		const useColor = single || (merged && colors.length === 1 && (!!effect.parameters?.color || !effect.parameters?.palette));

		effect.parameters ??= {};
		if (merged) {
			delete effect.parameters.color;
			delete effect.parameters.palette;
		}
		const defaultColor =
			colors.length === 1 &&
			colorDefinition?.knownDefault &&
			!colorDefinition.presenceMatters &&
			typeof colorDefinition.default === 'string' &&
			colors[0].toLowerCase() === colorDefinition.default.toLowerCase();

		if (colors.length && !defaultColor) {
			effect.parameters[merged && useColor ? 'color' : name] = useColor ? colors[0] : colors;
		} else {
			delete effect.parameters[name];
		}
		if (!Object.keys(effect.parameters).length) {
			delete effect.parameters;
		}
	});
};

const copy = async () => {
	const before = signature;

	if ((await onCopy(current)) && signature === before) {
		clean = before;
	}
};

const keydown = (event: KeyboardEvent) => {
	if (blocked || confirmNew) {
		return;
	}
	if (event.target instanceof HTMLInputElement || event.target instanceof HTMLTextAreaElement) {
		return;
	}
	const key = event.key.toLowerCase();

	if (event.ctrlKey && key === 'n') {
		event.preventDefault();
		if (dirty) {
			confirmNew = true;
		} else {
			reset();
		}
	} else if (event.ctrlKey && (key === 'c' || key === 'insert')) {
		event.preventDefault();
		void copy();
	} else if ((event.ctrlKey && key === 'v') || (event.shiftKey && key === 'insert')) {
		event.preventDefault();
		onPaste(dirty);
	}
};
</script>

<svelte:window onkeydown={keydown} />
<div class="builder" role="dialog" aria-modal="true" aria-label="Effect Builder">
	<header inert={blocked || confirmNew}>
		<button class="btn preset-tonal-surface" type="button" onclick={onClose}><ArrowLeft size={15} /> Go back</button
		><strong>Effect Builder</strong>
	</header>
	<div class="workspace" inert={blocked || confirmNew}>
		<BuilderJson
			{current}
			onNew={() => {
				if (dirty) {
					confirmNew = true;
				} else {
					reset();
				}
			}}
			onPaste={() => onPaste(dirty)}
			onCopy={() => void copy()}
		/>
		<StackEditor
			{stacks}
			bind:selected
			bind:selectedEffect
			bind:selectorOpen
			{metadata}
			{current}
			{playlist}
			{onChange}
			{updateStacks}
			{selectStack}
			{observePreview}
			{stripStyle}
			{previewKey}
			{setParameter}
			{setNumber}
			{getColors}
			{setColor}
			{setDuration}
		/>
		<BuilderPreview
			{playlist}
			{previewColors}
			onModeChange={(value) => {
				playlist = value === 'playlist';
				onChange(current, selected, playlist);
			}}
		/>
	</div>
	{#if confirmNew}
		<div class="backdrop">
			<div class="confirmation" role="alertdialog" aria-modal="true" aria-labelledby="discard-title">
				<strong id="discard-title">Discard changes?</strong>
				<p>Starting a new draft will discard the current changes.</p>
				<div class="actions">
					<button
						class="btn preset-tonal-surface"
						type="button"
						onclick={() => {
							confirmNew = false;
						}}
					>
						<X size={13} /> Cancel
					</button><button class="btn preset-tonal-surface" type="button" onclick={reset}><Check size={13} /> Discard</button>
				</div>
			</div>
		</div>
	{/if}
</div>
