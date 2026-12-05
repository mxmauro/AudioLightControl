<script lang="ts">
import CheckIcon from '@lucide/svelte/icons/check';
import FileXIcon from '@lucide/svelte/icons/file-x';
import LogOutIcon from '@lucide/svelte/icons/log-out';
import PowerIcon from '@lucide/svelte/icons/power';
import RefreshCwIcon from '@lucide/svelte/icons/refresh-cw';
import SaveIcon from '@lucide/svelte/icons/save';
import XIcon from '@lucide/svelte/icons/x';

let {
	title,
	summary,
	icon,
	busy = false,
	busyLabel = 'Saving…',
	oncancel,
	onconfirm
}: {
	title: string;
	summary: string;
	icon?: 'logout' | 'reboot' | 'discard' | 'save';
	busy?: boolean;
	busyLabel?: string;
	oncancel: () => void;
	onconfirm: () => void;
} = $props();
</script>

<div class="fixed inset-0 z-50 grid place-items-center bg-black/50 p-4" role="presentation">
	<div
		class="card bg-surface-100-900 mx-auto w-full max-w-xl space-y-4 p-4"
		role="dialog"
		aria-modal="true"
		aria-labelledby="confirmation-title"
		tabindex="-1"
	>
		<header>
			<h2 id="confirmation-title" class="flex items-center gap-3 text-base font-semibold text-primary-600-400">
				{#if icon === 'logout'}
					<LogOutIcon class="shrink-0 text-primary-500" aria-hidden="true" />
				{:else if icon === 'reboot'}
					<PowerIcon class="shrink-0 text-primary-500" aria-hidden="true" />
				{:else if icon === 'discard'}
					<FileXIcon class="shrink-0 text-primary-500" aria-hidden="true" />
				{:else if icon === 'save'}
					<SaveIcon class="shrink-0 text-primary-500" aria-hidden="true" />
				{/if}
				{title}
			</h2>
		</header>
		<p>{summary}</p>
		<footer class="form-actions">
			{#if busy}
				<span class="mr-auto flex items-center gap-2 text-sm" role="status"><RefreshCwIcon class="spin-360" />{busyLabel}</span>
			{/if}
			<button class="btn preset-filled-surface-500" type="button" disabled={busy} onclick={oncancel}><XIcon /> Cancel</button>
			<button class="btn preset-filled" type="button" disabled={busy} onclick={onconfirm}><CheckIcon /> Confirm</button>
		</footer>
	</div>
</div>
