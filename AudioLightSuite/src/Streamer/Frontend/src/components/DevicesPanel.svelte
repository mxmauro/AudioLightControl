<script lang="ts">
import { AudioLines, Lightbulb } from '@lucide/svelte';
import { humanize } from '../utils/EffectModel';
import type { AudioSources } from '../webview/AudioSources';
import type { DeviceState } from '../webview/Devices';
import PathEllipsis from './graphics/PathEllipsis.svelte';

// -----------------------------------------------------------------------------

interface DevicesPanelProp {
	sources: AudioSources | null;
	devices: DeviceState | null;
	selectedDevices: number[];
	deviceColors: (Uint8Array | null)[];
	selectDevice: (index: number, checked: boolean) => void;
	deviceGradient: (colors: Uint8Array | null | undefined) => string;
	onSelectSource: (index: number) => void;
	onSelectConfiguration: () => void;
}

// -----------------------------------------------------------------------------

let {
	sources,
	devices,
	selectedDevices,
	deviceColors,
	selectDevice,
	deviceGradient,
	onSelectSource,
	onSelectConfiguration
}: DevicesPanelProp = $props();
</script>

<section aria-label="Devices" class="devices-panel">
	<h2><AudioLines size={14} /> Audio source</h2>
	{#if sources}
		<p>{['No source selected', 'Switching', 'Active', 'Unavailable', 'Failed'][sources.status] ?? 'Unknown'}</p>
		<div class="source-list" role="radiogroup" aria-label="Audio source">
			<label class="source-option">
				<input
					class="radio"
					type="radio"
					name="audio-source"
					checked={!sources.sources.some((source) => source.selected)}
					onchange={() => onSelectSource(-1)}
				>
				<span>None</span>
			</label>
			{#each sources.sources as source (source.index)}
				<label class="source-option">
					<input class="radio" type="radio" name="audio-source" checked={source.selected} onchange={() => onSelectSource(source.index)}>
					<span>{source.name}</span>
				</label>
			{/each}
		</div>
	{:else}
		<p>Waiting for engine</p>
	{/if}
	<h2><Lightbulb size={14} /> Devices</h2>
	<div class="device-list">
		{#if devices?.devices.length}
			{#each devices.devices as device (device.index)}
				<div class="device">
					<label
						><input
							class="checkbox"
							type="checkbox"
							checked={selectedDevices.includes(device.index)}
							disabled={!device.manual}
							onchange={(event) => selectDevice(device.index, event.currentTarget.checked)}
						> <strong>{device.name}</strong></label
					><span>{humanize(device.type.replace(/Lighting$/, ''))} &#183; {device.status}</span>
					{#if deviceColors[device.index]}
						<div
							class="device-preview"
							role="img"
							aria-label="{device.name} output preview"
							style:background={deviceGradient(deviceColors[device.index])}
						></div>
					{/if}
				</div>
			{/each}
		{:else}
			<p>No devices configured</p>
		{/if}
	</div>
	<button type="button" class="btn preset-tonal-surface builder-button configuration-button" onclick={() => onSelectConfiguration()}>
		Choose configuration
	</button>
	{#if devices?.configPath}
		<p class="configuration-path"><PathEllipsis path={devices.configPath} /></p>
	{:else}
		<p class="configuration-path">No configuration loaded</p>
	{/if}
</section>
