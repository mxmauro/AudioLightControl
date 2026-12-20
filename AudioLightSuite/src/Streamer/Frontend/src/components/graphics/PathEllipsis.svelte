<script lang="ts">
import { onMount } from 'svelte';

// -----------------------------------------------------------------------------

interface PathEllipsisProp {
	path: string;
}

// -----------------------------------------------------------------------------

let { path }: PathEllipsisProp = $props();
let element: HTMLSpanElement;
let width = $state(0);
let context: CanvasRenderingContext2D | null = null;
let display = $state('');

// -----------------------------------------------------------------------------

const fitPath = (value: string, available: number): string => {
	if (!context || available <= 0) {
		return '';
	}
	const style = getComputedStyle(element);

	context.font = `${style.fontStyle} ${style.fontWeight} ${style.fontSize} ${style.fontFamily}`;
	if (context.measureText(value).width <= available) {
		return value;
	}
	const measure = (text: string) => context?.measureText(text).width ?? Number.POSITIVE_INFINITY;
	// Measure candidate prefixes rather than estimating character widths in a proportional font.
	const crop = (text: string, prefix: string, suffix: string): string => {
		const characters = Array.from(text);
		let low = 0;
		let high = characters.length;

		if (measure(prefix + suffix) > available) {
			return Array.from('...')
				.filter((_, index) => measure('.'.repeat(index + 1)) <= available)
				.join('');
		}
		while (low < high) {
			const count = Math.ceil((low + high) / 2);

			if (measure(prefix + characters.slice(0, count).join('') + suffix) <= available) {
				low = count;
			} else {
				high = count - 1;
			}
		}
		return prefix + characters.slice(0, low).join('') + suffix;
	};
	// Keep the final separator with the filename so the surviving path remains recognizable.
	const separator = Math.max(value.lastIndexOf('/'), value.lastIndexOf('\\'));

	if (separator < 0) {
		return crop(value, '', '...');
	}
	const folder = value.slice(0, separator);
	const filename = value.slice(separator);

	if (measure(`...${filename}`) > available) {
		return crop(filename, '...', '...');
	}
	return crop(folder, '', `...${filename}`);
};

onMount(() => {
	context = document.createElement('canvas').getContext('2d');
	const observer = new ResizeObserver((entries) => {
		width = entries[0]?.contentRect.width ?? 0;
	});

	observer.observe(element);
	return () => observer.disconnect();
});

$effect(() => {
	display = fitPath(path, width);
});
</script>

<span class="path-ellipsis" bind:this={element} title={path}
	><span aria-hidden="true">{display}</span><span class="sr-only">{path}</span></span
>

<style>
.path-ellipsis {
	display: block;
	min-width: 0;
	width: 100%;
	overflow: hidden;
	white-space: nowrap;
}
</style>
