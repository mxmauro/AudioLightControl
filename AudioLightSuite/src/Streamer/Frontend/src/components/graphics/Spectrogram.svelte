<script lang="ts">
import './Spectrogram.css';
import { onMount } from 'svelte';
import type { SpectralSample } from '../../webview/Visualization';

// -----------------------------------------------------------------------------

interface SpectrogramProp {
	history: SpectralSample[];
	fullScale: number;
}

// -----------------------------------------------------------------------------

let { history, fullScale }: SpectrogramProp = $props();
let canvas: HTMLCanvasElement;
let error = $state(false);
let pending: SpectralSample[] = [];

// -----------------------------------------------------------------------------

// Bound the pending history while rendering catches up with incoming audio frames.
$effect(() => {
	if (history.length) {
		pending.push(...history);
		if (pending.length > 1024) {
			pending.splice(0, pending.length - 1024);
		}
	}
});

onMount(() => {
	let gl: WebGLRenderingContext | null = null;
	let program: WebGLProgram | null = null;
	let texture: WebGLTexture | null = null;
	let bins = 0;
	let next = 0;
	let count = 0;
	let lastEnd = 0n;
	let columns: (Float32Array | null)[] = Array(1024).fill(null);
	let animation = 0;

	const initialize = () => {
		gl = canvas.getContext('webgl');
		texture = null;
		if (!gl?.getExtension('OES_texture_float')) {
			error = true;
			return;
		}
		const vertex = gl.createShader(gl.VERTEX_SHADER);
		const fragment = gl.createShader(gl.FRAGMENT_SHADER);

		if (!vertex || !fragment) {
			error = true;
			return;
		}
		gl.shaderSource(vertex, 'attribute vec2 p; varying vec2 uv; void main(){uv=(p+1.0)*0.5;gl_Position=vec4(p,0.0,1.0);}');
		gl.shaderSource(
			fragment,
			`precision highp float;
			varying vec2 uv; uniform sampler2D data; uniform float nextColumn; uniform float count; uniform float bins; uniform float fullScale;
			void main() {
				float back = floor((1.0-uv.x)*937.5);
				if (back >= count) { gl_FragColor=vec4(0.027,0.043,0.075,1.0); return; }
				float column = mod(nextColumn - 1.0 - back + 2048.0, 1024.0);
				float freq = 700.0*(exp(log(1.0+24000.0/700.0)*uv.y)-1.0);
				float bin = clamp(freq/24000.0*(bins-1.0), 0.0, bins-1.0);
				float magnitude = texture2D(data, vec2((column+0.5)/1024.0,(bin+0.5)/bins)).r;
				float level = clamp((20.0*log(max(magnitude/fullScale,0.000000000001))/log(10.0)+80.0)/80.0,0.0,1.0);
				vec3 color;
				if (level < 0.33) {
					color = mix(vec3(0.027, 0.043, 0.075), vec3(112.0, 0.0, 160.0) / 255.0, level / 0.33);
				} else if (level < 0.66) {
					color = mix(vec3(112.0, 0.0, 160.0) / 255.0, vec3(240.0, 32.0, 16.0) / 255.0, (level - 0.33) / 0.33);
				} else {
					color = mix(vec3(240.0, 32.0, 16.0) / 255.0, vec3(255.0, 224.0, 0.0) / 255.0, (level - 0.66) / 0.34);
				}
				gl_FragColor=vec4(color,1.0);
			}`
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
		const quad = gl.createBuffer();

		if (!quad) {
			error = true;
			return;
		}
		gl.bindBuffer(gl.ARRAY_BUFFER, quad);
		gl.bufferData(gl.ARRAY_BUFFER, new Float32Array([-1, -1, 1, -1, -1, 1, 1, 1]), gl.STATIC_DRAW);
		gl.useProgram(program);
		const position = gl.getAttribLocation(program, 'p');

		gl.enableVertexAttribArray(position);
		gl.vertexAttribPointer(position, 2, gl.FLOAT, false, 0, 0);
		error = false;
	};

	const createTexture = () => {
		if (!gl || !bins || bins > gl.getParameter(gl.MAX_TEXTURE_SIZE)) {
			error = true;
			return;
		}
		texture = gl.createTexture();
		if (!texture) {
			error = true;
			return;
		}
		gl.bindTexture(gl.TEXTURE_2D, texture);
		gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.NEAREST);
		gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MAG_FILTER, gl.NEAREST);
		gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_S, gl.CLAMP_TO_EDGE);
		gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_T, gl.CLAMP_TO_EDGE);
		gl.texImage2D(gl.TEXTURE_2D, 0, gl.LUMINANCE, 1024, bins, 0, gl.LUMINANCE, gl.FLOAT, null);
		if (gl.getError() !== gl.NO_ERROR) {
			error = true;
			texture = null;
			return;
		}
		columns.forEach((column, index) => {
			if (column && gl) {
				gl.texSubImage2D(gl.TEXTURE_2D, 0, index, 0, 1, bins, gl.LUMINANCE, gl.FLOAT, column);
			}
		});
	};

	const append = (column: Float32Array) => {
		if (!gl || !texture) {
			return;
		}
		columns[next] = column;
		gl.texSubImage2D(gl.TEXTURE_2D, 0, next, 0, 1, bins, gl.LUMINANCE, gl.FLOAT, column);
		next = (next + 1) % 1024;
		count = Math.min(1024, count + 1);
	};

	const render = () => {
		if (gl && program && !gl.isContextLost()) {
			while (pending.length) {
				const sample = pending.shift();

				if (!sample || sample.magnitudes.length < 2) {
					continue;
				}
				if (bins !== sample.magnitudes.length) {
					// A changed FFT size invalidates the existing texture and time history.
					bins = sample.magnitudes.length;
					next = 0;
					count = 0;
					lastEnd = 0n;
					columns = Array(1024).fill(null);
					if (texture) {
						gl.deleteTexture(texture);
					}
					texture = null;
				}
				if (!texture) {
					createTexture();
				}
				if (!texture) {
					break;
				}
				// Preserve the time axis when history frames were missed or capture restarted.
				if (lastEnd && sample.endSampleIndex > lastEnd) {
					const missing = Number((sample.endSampleIndex - lastEnd) / 512n) - 1;

					for (let index = 0; index < Math.min(1024, Math.max(0, missing)); index++) {
						append(new Float32Array(bins));
					}
				} else if (lastEnd && sample.endSampleIndex <= lastEnd) {
					next = 0;
					count = 0;
					columns = Array(1024).fill(null);
				}
				append(sample.magnitudes);
				lastEnd = sample.endSampleIndex;
			}
			if (!texture && bins) {
				createTexture();
			}
			const width = Math.max(1, Math.round(canvas.clientWidth * devicePixelRatio));
			const height = Math.max(1, Math.round(canvas.clientHeight * devicePixelRatio));

			if (canvas.width !== width || canvas.height !== height) {
				canvas.width = width;
				canvas.height = height;
			}
			gl.viewport(0, 0, width, height);
			gl.clearColor(0.027, 0.043, 0.075, 1);
			gl.clear(gl.COLOR_BUFFER_BIT);
			if (texture && fullScale > 0) {
				gl.useProgram(program);
				gl.bindTexture(gl.TEXTURE_2D, texture);
				gl.uniform1f(gl.getUniformLocation(program, 'nextColumn'), next);
				gl.uniform1f(gl.getUniformLocation(program, 'count'), count);
				gl.uniform1f(gl.getUniformLocation(program, 'bins'), bins);
				gl.uniform1f(gl.getUniformLocation(program, 'fullScale'), fullScale);
				gl.drawArrays(gl.TRIANGLE_STRIP, 0, 4);
			}
		}
		animation = requestAnimationFrame(render);
	};
	const lost = (event: Event) => {
		event.preventDefault();
		error = true;
	};

	canvas.addEventListener('webglcontextlost', lost);
	canvas.addEventListener('webglcontextrestored', initialize);
	initialize();
	animation = requestAnimationFrame(render);
	return () => {
		cancelAnimationFrame(animation);
		canvas.removeEventListener('webglcontextlost', lost);
		canvas.removeEventListener('webglcontextrestored', initialize);
	};
});
</script>

<div class="spectrogram chart">
	<canvas bind:this={canvas} aria-label="Ten second audio spectrogram"></canvas><span class="top">24 kHz</span
	><span class="bottom">0 Hz</span>
	<div class="time"><span>10 secs ago</span><span>Now</span></div>
</div>
{#if error}
	<p class="spectrogram-error" role="alert">WebGL spectrogram is unavailable.</p>
{/if}
