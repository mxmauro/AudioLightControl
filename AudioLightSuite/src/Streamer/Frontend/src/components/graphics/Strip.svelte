<script lang="ts">
import './Strip.css';
import { onMount } from 'svelte';

// -----------------------------------------------------------------------------

interface StripProp {
	colors: Uint8Array;
}

// -----------------------------------------------------------------------------

let { colors }: StripProp = $props();
let canvas: HTMLCanvasElement;
let unavailable = $state(false);

// -----------------------------------------------------------------------------

onMount(() => {
	let gl: WebGLRenderingContext | null = canvas.getContext('webgl');
	let animation = 0;
	const restored = () => {
		gl = canvas.getContext('webgl');
		unavailable = !gl;
	};
	const lost = (event: Event) => {
		event.preventDefault();
		unavailable = true;
	};
	const render = () => {
		if (gl && !gl.isContextLost()) {
			const width = Math.max(1, Math.round(canvas.clientWidth * devicePixelRatio));
			const height = Math.max(1, Math.round(canvas.clientHeight * devicePixelRatio));

			if (canvas.width !== width || canvas.height !== height) {
				canvas.width = width;
				canvas.height = height;
			}
			gl.viewport(0, 0, width, height);
			gl.disable(gl.SCISSOR_TEST);
			gl.clearColor(0.027, 0.043, 0.075, 1);
			gl.clear(gl.COLOR_BUFFER_BIT);
			gl.enable(gl.SCISSOR_TEST);
			// Draw each RGB sample into its proportional section of the preview strip.
			const count = Math.floor(colors.length / 3);

			for (let index = 0; index < count; index++) {
				const left = Math.floor((index * width) / count);
				const right = Math.floor(((index + 1) * width) / count);

				gl.scissor(left, 0, right - left, height);
				gl.clearColor(colors[index * 3] / 255, colors[index * 3 + 1] / 255, colors[index * 3 + 2] / 255, 1);
				gl.clear(gl.COLOR_BUFFER_BIT);
			}
			gl.disable(gl.SCISSOR_TEST);
		}
		animation = requestAnimationFrame(render);
	};

	canvas.addEventListener('webglcontextlost', lost);
	canvas.addEventListener('webglcontextrestored', restored);
	unavailable = !gl;
	animation = requestAnimationFrame(render);
	return () => {
		cancelAnimationFrame(animation);
		canvas.removeEventListener('webglcontextlost', lost);
		canvas.removeEventListener('webglcontextrestored', restored);
	};
});
</script>

<canvas class="strip-visual" bind:this={canvas} aria-label="Effect strip preview"></canvas>
{#if unavailable}
	<p class="strip-visual-error" role="alert">WebGL preview is unavailable.</p>
{/if}
