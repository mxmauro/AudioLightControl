import { flushSync, mount, tick, unmount } from 'svelte';
import './src/App.css';
import EffectBuilder from './src/pages/EffectBuilder.svelte';
import type { Effect, LightingDraft } from './src/utils/EffectModel';

const result = document.querySelector('#result') as HTMLElement;
const changes: { draft: LightingDraft; selected: number; playlist: boolean }[] = [];
const previews: { key: string; effect: Effect }[][] = [];
const pastes: boolean[] = [];
const copies: LightingDraft[] = [];
let resolveCopy: ((value: boolean) => void) | undefined;

const assert = (condition: unknown, message: string) => {
	if (!condition) {
		throw new Error(message);
	}
};
const findButton = (text: string) => {
	const button = [...document.querySelectorAll('button')].find((item) => item.textContent?.trim() === text);
	assert(button, `Missing button: ${text}`);
	return button as HTMLButtonElement;
};
const click = async (button: HTMLElement) => {
	button.click();
	await tick();
};
const input = async (label: string, value: string) => {
	const element = document.querySelector(`input[aria-label="${label}"]`) as HTMLInputElement;
	assert(element, `Missing input: ${label}`);
	element.value = value;
	element.dispatchEvent(new Event('change', { bubbles: true }));
	await tick();
};

const run = async () => {
	const app = mount(EffectBuilder, {
		target: document.querySelector('#app') as HTMLElement,
		props: {
			metadata: {
				scanner: {
					$outputs: { type: 'outputs', channels: ['rgb', 'white', 'strobe'] },
					cycleMs: { type: 'number', min: 0, max: 3600000, default: 3300, legacySpeedBaseMs: 3267.9739 },
					direction: { type: 'direction', default: 'forward' },
					mirror: { type: 'boolean', default: false },
					color: { type: 'color', default: '#ff0000', knownDefault: true }
				},
				'band-crossfade': {
					palette: { type: 'palette', automatic: true },
					colorCycleSeconds: { type: 'number', min: 0.1, max: 600, default: 1 },
					transitionMs: { type: 'number', min: 0, max: 60000, default: 200 },
					brightness: { type: 'number', min: 0, max: 100, default: 100 },
					direction: { type: 'direction', default: 'forward' },
					solid: { type: 'boolean', default: false }
				}
			},
			previewColors: new Uint8Array(72),
			smallPreviews: {},
			onSmallPreviews: (items: { key: string; effect: Effect }[]) => previews.push(items),
			onChange: (draft: LightingDraft, selected: number, playlist: boolean) => changes.push({ draft, selected, playlist }),
			onClose: () => {},
			onCopy: (draft: LightingDraft) => {
				copies.push(structuredClone(draft));
				return new Promise<boolean>((resolve) => (resolveCopy = resolve));
			},
			onPaste: (dirty: boolean) => pastes.push(dirty)
		}
	});
	flushSync();
	assert(document.querySelectorAll('.stack:not(.rotation-panel)').length === 1, 'A new builder should start with one stack');
	assert(!app.isDirty(), 'The initial stack should be clean');
	assert(!document.querySelector('.preview-panel')?.textContent?.includes('Add an effect'), 'Preview should not show placeholder text');
	app.loadDraft({ type: 'auto', effects: [[{ id: 'scanner', parameters: { speed: 140 } }, { id: 'scanner' }], [{ id: 'scanner' }]] });
	await tick();
	assert(!app.isDirty(), 'Loaded draft should be clean');
	assert(document.querySelectorAll('.stack:not(.rotation-panel)').length === 2, 'Two stacks should render');
	assert(document.querySelectorAll('.effect').length === 3, 'Three effects should render');
	assert(!document.querySelector('.preview-panel')?.textContent?.includes('Scanner'), 'Preview should not show the effect name');
	assert(document.querySelector('.effect-output-badges')?.tagName === 'SPAN', 'Output badges should be a legend');
	assert((document.querySelector('input[aria-label="Cycle"]') as HTMLInputElement)?.value === '2300',
		'Legacy speed should appear as a rounded cycle time');
	const mirrorSwitch = document.querySelector('input[aria-label="Mirror"]') as HTMLInputElement;
	assert(mirrorSwitch && !mirrorSwitch.checked, 'Mirror should default to off');
	await click(mirrorSwitch);
	assert((changes.at(-1)?.draft.effects as Effect[][])[0][0].parameters?.mirror === true, 'Mirror should update the draft');
	await click(mirrorSwitch);
	assert((changes.at(-1)?.draft.effects as Effect[][])[0][0].parameters?.mirror === undefined, 'Default Mirror should be omitted');
	await click(document.querySelector('button[aria-label="Preview mode"]') as HTMLButtonElement);
	const playlistOption = [...document.querySelectorAll('[role="option"]')].find((item) => item.textContent?.trim() === 'Entire playlist');
	assert(playlistOption, 'Preview mode should show its themed options');
	(playlistOption as HTMLElement).click();
	await tick();
	assert(changes.at(-1)?.playlist === true, 'Preview mode should request the playlist');
	const previewSelector = document.querySelector('button[aria-label="Preview mode"]') as HTMLButtonElement;
	await click(previewSelector);
	const selectedPlaylist = [...document.querySelectorAll('[role="option"]')].find((item) => item.textContent?.trim() === 'Entire playlist');
	assert(selectedPlaylist, 'Selected preview option should be present');
	await click(selectedPlaylist as HTMLElement);
	assert(previewSelector.getAttribute('aria-expanded') === 'false', 'Selecting the current preview option should close the dropdown');
	await click(document.querySelector('button[aria-label="Direction"]') as HTMLButtonElement);
	const reverseOption = [...document.querySelectorAll('[role="option"]')].find((item) => item.textContent?.trim() === 'Reverse');
	assert(reverseOption, 'Direction should show its themed options');
	(reverseOption as HTMLElement).click();
	await tick();
	assert((changes.at(-1)?.draft.effects as Effect[][])[0][0].parameters?.direction === 'reverse', 'Direction should update the draft');
	await click(document.querySelector('button[aria-label="Direction"]') as HTMLButtonElement);
	const forwardOption = [...document.querySelectorAll('[role="option"]')].find((item) => item.textContent?.trim() === 'Forward');
	assert(forwardOption, 'Direction should offer its default value');
	(forwardOption as HTMLElement).click();
	await tick();
	assert(!(changes.at(-1)?.draft.effects as Effect[][])[0][0].parameters?.direction, 'Default direction should be omitted');
	assert(document.querySelector('pre')?.textContent?.includes('"scanner"'), 'Default effects should use the string shorthand');
	await input('Cycle', '1600');
	assert(app.isDirty(), 'Changing a parameter should mark the draft dirty');
	assert((changes.at(-1)?.draft.effects as Effect[][])[0][0].parameters?.cycleMs === 1600, 'Numeric edit should update the draft');
	await input('Color 1', '#00ff00');
	assert((changes.at(-1)?.draft.effects as Effect[][])[0][0].parameters?.color === '#00ff00', 'Color edit should update the draft');
	await click(document.querySelector('button[aria-label="Move effect down"]') as HTMLButtonElement);
	assert((changes.at(-1)?.draft.effects as Effect[][])[0][1].parameters?.cycleMs === 1600, 'Effect should move down');
	await click(document.querySelector('button[aria-label="Move stack down"]') as HTMLButtonElement);
	assert(changes.at(-1)?.selected === 1, 'Moved stack should remain selected');
	const minimum = document.querySelector('#rotation-min') as HTMLInputElement;
	minimum.value = '35000';
	minimum.dispatchEvent(new Event('change', { bubbles: true }));
	await tick();
	assert(changes.at(-1)?.draft.rotation?.minDurationMs === 35000, 'Rotation edit should update the draft');
	await click(findButton('Copy JSON'));
	assert(copies.length === 1, 'Copy should send the draft');
	await input('Cycle', '1500');
	resolveCopy?.(true);
	await tick();
	assert(app.isDirty(), 'An edit made while copy is pending must remain dirty');
	await click(findButton('Paste'));
	assert(pastes.at(-1) === true, 'Paste should receive dirty state');
	await click(findButton('New'));
	assert(document.querySelector('[role="alertdialog"]'), 'New should ask before discarding changes');
	await click(findButton('Cancel'));
	assert(!document.querySelector('[role="alertdialog"]'), 'Cancel should keep the draft');
	window.dispatchEvent(new KeyboardEvent('keydown', { key: 'v', ctrlKey: true, bubbles: true }));
	assert(pastes.length === 2 && pastes.at(-1) === true, 'Paste shortcut should preserve dirty state');
	await click(findButton('New'));
	await click(findButton('Discard'));
	assert(!app.isDirty(), 'Discard should reset dirty state');
	assert(document.querySelectorAll('.stack:not(.rotation-panel)').length === 1, 'New should create one initial stack');
	await click(findButton('Stack'));
	assert(app.isDirty(), 'An empty stack should mark the draft dirty');
	const selector = document.querySelector('button[aria-label="Effect type"]') as HTMLButtonElement;
	await click(selector);
	assert(previews.some((items) => items.some((item) => item.key === 'default:scanner')), 'Opening the selector should request default previews');
	const option = document.querySelector('[role="option"]') as HTMLElement;
	assert(option, 'Effect selector should show an option');
	option.click();
	await tick();
	await click(selector);
	const selectedEffectOption = [...document.querySelectorAll('[role="option"]')].find((item) => item.getAttribute('aria-selected') === 'true');
	assert(selectedEffectOption, 'Selected effect option should be present');
	await click(selectedEffectOption as HTMLElement);
	assert(selector.getAttribute('aria-expanded') === 'false', 'Selecting the current effect should close the dropdown');
	await click(findButton('Effect'));
	assert(document.querySelectorAll('.effect').length === 1, 'Adding an effect should render its editor');
	await click(document.querySelector('button[aria-label="Remove effect"]') as HTMLButtonElement);
	assert(document.querySelectorAll('.effect').length === 0, 'Removing an effect should update the editor');
	await click(document.querySelector('button[aria-label="Remove stack"]') as HTMLButtonElement);
	assert(!app.isDirty(), 'Removing the empty stack should restore the clean draft');
	await click(document.querySelector('button[aria-label="Effect type"]') as HTMLButtonElement);
	const bandCrossfade = [...document.querySelectorAll('[role="option"]')].find((item) => item.textContent?.trim() === 'Band crossfade');
	assert(bandCrossfade, 'Band crossfade should be selectable');
	(bandCrossfade as HTMLElement).click();
	await tick();
	await click(findButton('Effect'));
	assert(document.querySelector('button[aria-label="Direction"]'), 'Band crossfade should expose direction');
	assert((document.querySelector('input[aria-label="Color cycle"]') as HTMLInputElement)?.value === '1000',
		'Band crossfade should default to a 1000 ms hold');
	assert((document.querySelector('input[aria-label="Transition"]') as HTMLInputElement)?.value === '200',
		'Band crossfade should default to a 200 ms transition');
	const solidSwitch = document.querySelector('input[aria-label="Solid"]') as HTMLInputElement;
	assert(solidSwitch && !solidSwitch.checked, 'Band crossfade should default to a disabled Solid switch');
	await click(solidSwitch);
	await input('Transition', '0');
	assert((changes.at(-1)?.draft.effects as Effect[])[0].parameters?.solid === true, 'Solid mode should update the draft');
	assert((changes.at(-1)?.draft.effects as Effect[])[0].parameters?.transitionMs === 0, 'Zero transition should update the draft');
	assert(document.querySelector('pre')?.textContent?.includes('"band-crossfade"'), 'Band crossfade should appear in JSON');
	app.loadDraft({ type: 'auto', effects: Array.from({ length: 12 }, () => ({ id: 'scanner' })) });
	await tick();
	const builder = document.querySelector('.builder') as HTMLElement;
	const editor = document.querySelector('.builder .editor') as HTMLElement;

	assert(editor.scrollHeight > editor.clientHeight, 'The effect stack should scroll inside the editor');
	assert(builder.scrollHeight <= builder.clientHeight + 1, 'The builder should not overflow when the stack starts at the top');
	editor.scrollTop = editor.scrollHeight;
	await tick();
	const lastMirror = [...editor.querySelectorAll<HTMLInputElement>('input[aria-label="Mirror"]')].at(-1);
	assert(lastMirror, 'The last effect should expose its Mirror switch');
	lastMirror?.focus();
	assert(document.activeElement === lastMirror, 'The scrolled switch should remain keyboard focusable');
	assert(builder.scrollHeight <= builder.clientHeight + 1, 'The builder should not overflow when the stack is scrolled');
	await input('Cycle', '1700');
	const savedSession = app.getSession();
	const wasDirty = app.isDirty();
	await unmount(app);
	const restored = mount(EffectBuilder, {
		target: document.querySelector('#app') as HTMLElement,
		props: {
			metadata: { scanner: { cycleMs: { type: 'number', min: 0, max: 3600000, default: 3300 } } },
			initialSession: savedSession,
			previewColors: new Uint8Array(72),
			smallPreviews: {},
			onSmallPreviews: () => {},
			onChange: (draft: LightingDraft, selected: number, playlist: boolean) => changes.push({ draft, selected, playlist }),
			onClose: () => {},
			onCopy: async () => true,
			onPaste: () => {}
		}
	});
	flushSync();
	assert(document.querySelectorAll('.effect').length === 12, 'Reopening should restore all effects');
	assert(restored.isDirty() === wasDirty, 'Reopening should preserve the dirty state');
	assert(JSON.stringify(restored.getSession()) === JSON.stringify(savedSession), 'Reopening should restore the complete session');
	assert((changes.at(-1)?.draft.effects as Effect[]).length === 12, 'Reopening should restart the saved preview');
	result.textContent = 'PASS';
};

run().catch((error: unknown) => {
	result.textContent = `FAIL: ${error instanceof Error ? error.stack : String(error)}`;
});
