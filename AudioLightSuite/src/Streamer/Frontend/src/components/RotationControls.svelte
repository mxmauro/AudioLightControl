<script lang="ts">
import type { LightingDraft } from '../utils/EffectModel';

// -----------------------------------------------------------------------------

interface RotationControlsProp {
	rotation: NonNullable<LightingDraft['rotation']>;
	onDuration: (event: Event, field: 'minDurationMs' | 'maxDurationMs') => void;
}

// -----------------------------------------------------------------------------

let { rotation, onDuration }: RotationControlsProp = $props();
</script>

<div class="stack rotation-panel">
	<strong>Rotation</strong>
	<div class="parameter">
		<label for="rotation-min">Minimum</label>
		<div class="numeric">
			<input
				id="rotation-min"
				type="number"
				required
				min="100"
				max="4294967295"
				class="input time-input"
				step="100"
				value={rotation.minDurationMs}
				onchange={(event) => onDuration(event, 'minDurationMs')}
			>
			<span>ms</span>
		</div>
	</div>
	<div class="parameter">
		<label for="rotation-max">Maximum</label>
		<div class="numeric">
			<input
				id="rotation-max"
				type="number"
				required
				min="100"
				max="4294967295"
				class="input time-input"
				step="100"
				value={rotation.maxDurationMs}
				onchange={(event) => onDuration(event, 'maxDurationMs')}
			>
			<span>ms</span>
		</div>
	</div>
</div>
