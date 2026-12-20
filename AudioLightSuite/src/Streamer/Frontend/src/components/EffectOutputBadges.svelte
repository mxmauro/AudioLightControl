<script lang="ts">
import dimmerIcon from '../assets/icons/effect-capabilities/dimmer.svg';
import panIcon from '../assets/icons/effect-capabilities/pan.svg';
import rgbIcon from '../assets/icons/effect-capabilities/rgb-color.svg';
import rgbStripIcon from '../assets/icons/effect-capabilities/rgb-strip-colors.svg';
import strobeIcon from '../assets/icons/effect-capabilities/strobe.svg';
import tiltIcon from '../assets/icons/effect-capabilities/tilt.svg';
import uvIcon from '../assets/icons/effect-capabilities/uv-color.svg';
import whiteIcon from '../assets/icons/effect-capabilities/white-color.svg';
import { type Effect, type EffectChannel, type EffectMetadata, effectChannels } from '../utils/EffectModel';

// -----------------------------------------------------------------------------

interface EffectOutputBadgesProp {
	effect: Effect;
	metadata: EffectMetadata;
	potential?: boolean;
}

let { effect, metadata, potential = false }: EffectOutputBadgesProp = $props();
const labels: Record<EffectChannel, string> = {
	rgb: 'Solid RGB',
	'rgb-strip': 'RGB strip',
	white: 'White',
	uv: 'UV',
	dimmer: 'Dimmer',
	pan: 'Pan',
	tilt: 'Tilt',
	strobe: 'Strobe'
};
const icons: Record<EffectChannel, string> = {
	rgb: rgbIcon,
	'rgb-strip': rgbStripIcon,
	white: whiteIcon,
	uv: uvIcon,
	dimmer: dimmerIcon,
	pan: panIcon,
	tilt: tiltIcon,
	strobe: strobeIcon
};
let channels = $derived(effectChannels(effect, metadata));
</script>

{#if channels.length}
	<span
		class="effect-output-badges"
		role="img"
		aria-label="{potential ? 'Possible outputs' : 'Outputs'}: {channels.map((channel) => labels[channel]).join(', ')}"
		title="{potential ? 'Possible outputs' : 'Outputs'}: {channels.map((channel) => labels[channel]).join(', ')}"
	>
		{#each channels as channel (channel)}
			<span class="effect-output-badge"><img src={icons[channel]} width="18" height="18" alt=""></span>
		{/each}
	</span>
{/if}
