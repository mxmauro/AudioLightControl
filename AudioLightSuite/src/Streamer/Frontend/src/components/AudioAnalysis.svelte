<script lang="ts">
import { Activity } from '@lucide/svelte';
import type { SpectralSample } from '../webview/Visualization';
import Spectrogram from './graphics/Spectrogram.svelte';
import Spectrum from './graphics/Spectrum.svelte';

// -----------------------------------------------------------------------------

interface AudioAnalysisProp {
	spectrum: number[];
	bands: number[];
	spectralHistory: SpectralSample[];
	fftFullScale: number;
	audioStatus: string;
}

// -----------------------------------------------------------------------------

let { spectrum, bands, spectralHistory, fftFullScale, audioStatus }: AudioAnalysisProp = $props();
</script>

<section aria-label="Audio analysis" class="analysis-panel">
	<h2><Activity size={14} /> Audio analysis</h2>
	<Spectrum values={spectrum} {bands} />
	<Spectrogram history={spectralHistory} fullScale={fftFullScale} />
	<p class="audio-status">{audioStatus}</p>
</section>
