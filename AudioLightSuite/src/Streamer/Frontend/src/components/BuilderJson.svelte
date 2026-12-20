<script lang="ts">
import { CirclePlus, Copy } from '@lucide/svelte';
import { formatEffectsPreview, type LightingDraft } from '../utils/EffectModel';

// -----------------------------------------------------------------------------

interface BuilderJsonProp {
	current: LightingDraft;
	onNew: () => void;
	onPaste: () => void;
	onCopy: () => void;
}

// -----------------------------------------------------------------------------

let { current, onNew, onPaste, onCopy }: BuilderJsonProp = $props();
</script>

<section class="panel json-panel">
	<h2>Effects JSON</h2>
	<pre>{formatEffectsPreview(current)}</pre>
	<div class="actions">
		<button class="btn preset-tonal-surface" type="button" onclick={onNew}><CirclePlus size={13} /> New</button
		><button class="btn preset-tonal-surface" type="button" onclick={onPaste}>Paste</button
		><button class="btn preset-tonal-surface" type="button" onclick={onCopy}><Copy size={13} /> Copy JSON</button>
	</div>
</section>
