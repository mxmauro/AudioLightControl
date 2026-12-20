<script lang="ts">
import './Spectrum.css';
import { onMount } from 'svelte';

// -----------------------------------------------------------------------------

const bandColors = [
	[255, 64, 64],
	[255, 112, 48],
	[255, 160, 32],
	[255, 208, 0],
	[196, 224, 0],
	[112, 224, 64],
	[32, 208, 128],
	[32, 192, 192],
	[32, 144, 255],
	[80, 112, 255],
	[144, 96, 255],
	[208, 80, 255],
	[255, 80, 208],
	[255, 255, 255]
];
const SAMPLE_RATE = 48000;
const MIN_FREQUENCY = 20;
const MAX_FREQUENCY = 20000;

// -----------------------------------------------------------------------------

interface SpectrumProp {
	values: number[];
	bands: number[];
}

// -----------------------------------------------------------------------------

let { values, bands }: SpectrumProp = $props();
let canvas: HTMLCanvasElement;
let error = $state(false);

// -----------------------------------------------------------------------------

onMount(() => {
	let gl: WebGLRenderingContext | null = null;
	let program: WebGLProgram | null = null;
	let buffer: WebGLBuffer | null = null;
	let useBandColor: WebGLUniformLocation | null = null;
	let bandColor: WebGLUniformLocation | null = null;
	let frame = 0;

	// Recreate the shaders and buffer when the WebGL context is restored.
	const initialize = () => {
		gl = canvas.getContext('webgl');
		if (!gl) {
			error = true;
			return;
		}
		const vertex = gl.createShader(gl.VERTEX_SHADER);
		const fragment = gl.createShader(gl.FRAGMENT_SHADER);

		if (!vertex || !fragment) {
			error = true;
			return;
		}
		gl.shaderSource(
			vertex,
			'attribute vec2 position; varying float intensity; void main(){intensity=(position.y+1.0)*0.5;gl_Position=vec4(position,0.,1.);}'
		);
		gl.shaderSource(
			fragment,
			'precision mediump float; varying float intensity; uniform vec3 bandColor; uniform float useBandColor; void main(){float h=clamp(intensity,0.0,1.0);vec3 fire=mix(vec3(0.65,0.02,0.0),vec3(1.0,0.95,0.18),h);gl_FragColor=vec4(mix(fire,bandColor,useBandColor),1.0);}'
		);
		gl.compileShader(vertex);
		gl.compileShader(fragment);
		program = gl.createProgram();
		if (!program) {
			error = true;
			return;
		}
		gl.attachShader(program, vertex);
		gl.attachShader(program, fragment);
		gl.linkProgram(program);
		if (
			!gl.getShaderParameter(vertex, gl.COMPILE_STATUS) ||
			!gl.getShaderParameter(fragment, gl.COMPILE_STATUS) ||
			!gl.getProgramParameter(program, gl.LINK_STATUS)
		) {
			error = true;
			return;
		}
		buffer = gl.createBuffer();
		useBandColor = gl.getUniformLocation(program, 'useBandColor');
		bandColor = gl.getUniformLocation(program, 'bandColor');
		error = !buffer;
	};

	const render = () => {
		if (gl && program && buffer && !gl.isContextLost()) {
			const width = Math.max(1, Math.round(canvas.clientWidth * devicePixelRatio));
			const height = Math.max(1, Math.round(canvas.clientHeight * devicePixelRatio));

			if (canvas.width !== width || canvas.height !== height) {
				canvas.width = width;
				canvas.height = height;
			}
			gl.viewport(0, 0, width, height);
			gl.clearColor(0.035, 0.055, 0.09, 1);
			gl.clear(gl.COLOR_BUFFER_BIT);
			gl.useProgram(program);
			gl.bindBuffer(gl.ARRAY_BUFFER, buffer);
			const location = gl.getAttribLocation(program, 'position');

			gl.enableVertexAttribArray(location);
			gl.vertexAttribPointer(location, 2, gl.FLOAT, false, 0, 0);
			gl.uniform1f(useBandColor, 0);
			gl.viewport(0, Math.floor(height * 0.4), width, Math.ceil(height * 0.6));
			// Resample onto logarithmic pixel positions without changing the analyzer's FFT data.
			const pointCount = values.length > 1 ? Math.max(2, width) : 0;
			const vertices = new Float32Array(pointCount * 2);
			const binScale = (values.length - 1) / (SAMPLE_RATE / 2);
			const frequencyRatio = MAX_FREQUENCY / MIN_FREQUENCY;

			for (let index = 0; index < pointCount; index++) {
				const frequency = MIN_FREQUENCY * frequencyRatio ** (index / (pointCount - 1));
				const nextFrequency = MIN_FREQUENCY * frequencyRatio ** (Math.min(index + 1, pointCount - 1) / (pointCount - 1));
				const first = Math.min(values.length - 1, Math.floor(frequency * binScale));
				const last = Math.min(values.length - 1, Math.max(first, Math.floor(nextFrequency * binScale)));
				const fraction = frequency * binScale - first;
				// Smooth sparse low-frequency bins, while keeping interpolation within neighboring values.
				const previous = values[Math.max(0, first - 1)];
				const current = values[first];
				const next = values[Math.min(first + 1, values.length - 1)];
				const following = values[Math.min(first + 2, values.length - 1)];
				const square = fraction * fraction;
				const cube = square * fraction;
				let value =
					(2 * cube - 3 * square + 1) * current +
					(cube - 2 * square + fraction) * (next - previous) * 0.5 +
					(-2 * cube + 3 * square) * next +
					(cube - square) * (following - current) * 0.5;

				value = Math.max(Math.min(current, next), Math.min(Math.max(current, next), value));
				// Preserve narrow peaks when several high-frequency bins share one pixel.
				if (last > first + 1) {
					for (let bin = first + 1; bin <= last; bin++) {
						value = Math.max(value, values[bin]);
					}
				}
				vertices[index * 2] = -1 + (2 * index) / (pointCount - 1);
				vertices[index * 2 + 1] = -1 + 2 * Math.max(0, Math.min(1, value));
			}
			gl.bufferData(gl.ARRAY_BUFFER, vertices, gl.DYNAMIC_DRAW);
			gl.drawArrays(gl.LINE_STRIP, 0, pointCount);
			gl.viewport(0, 0, width, Math.floor(height * 0.35));
			const bars = new Float32Array(bands.length * 12);

			bands.forEach((value, index) => {
				const left = -1 + (2 * index) / bands.length;
				const right = left + 1.75 / bands.length;
				const top = -1 + 2 * Math.max(0, Math.min(1, value));

				bars.set([left, -1, right, -1, right, top, left, -1, right, top, left, top], index * 12);
			});
			gl.bufferData(gl.ARRAY_BUFFER, bars, gl.DYNAMIC_DRAW);
			gl.uniform1f(useBandColor, 1);
			const context = gl;

			bands.forEach((_, index) => {
				const color = bandColors[index % bandColors.length];

				context.uniform3f(bandColor, color[0] / 255, color[1] / 255, color[2] / 255);
				context.drawArrays(context.TRIANGLES, index * 6, 6);
			});
		}
		frame = requestAnimationFrame(render);
	};

	const lost = (event: Event) => {
		event.preventDefault();
		error = true;
	};

	canvas.addEventListener('webglcontextlost', lost);
	canvas.addEventListener('webglcontextrestored', initialize);
	initialize();
	frame = requestAnimationFrame(render);
	return () => {
		cancelAnimationFrame(frame);
		canvas.removeEventListener('webglcontextlost', lost);
		canvas.removeEventListener('webglcontextrestored', initialize);
	};
});
</script>

<canvas class="spectrum-visual" bind:this={canvas} aria-label="Spectrum and band levels"></canvas>
{#if error}
	<p class="spectrum-visual-error" role="alert">WebGL is unavailable. Audio processing continues while graphics are unavailable.</p>
{/if}
