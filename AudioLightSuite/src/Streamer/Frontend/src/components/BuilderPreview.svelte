<script lang="ts">
import BuilderSelect from './BuilderSelect.svelte';
import Strip from './graphics/Strip.svelte';

// -----------------------------------------------------------------------------

interface BuilderPreviewProp {
	playlist: boolean;
	previewColors: Uint8Array;
	onModeChange: (value: string) => void;
}

// -----------------------------------------------------------------------------

let { playlist, previewColors, onModeChange }: BuilderPreviewProp = $props();
</script>

<section class="panel preview-panel">
	<div class="heading">
		<h2>Preview</h2>
		<BuilderSelect
			label="Preview mode"
			value={playlist ? 'playlist' : 'stack'}
			options={[
				{ value: 'stack', label: 'Selected stack' },
				{ value: 'playlist', label: 'Entire playlist' }
			]}
			onChange={onModeChange}
		/>
	</div>
	<Strip colors={previewColors} />
</section>
