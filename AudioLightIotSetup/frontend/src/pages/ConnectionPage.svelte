<script lang="ts">
import EyeIcon from '@lucide/svelte/icons/eye';
import EyeOffIcon from '@lucide/svelte/icons/eye-off';
import FingerprintIcon from '@lucide/svelte/icons/fingerprint';
import LogInIcon from '@lucide/svelte/icons/log-in';
import PlugIcon from '@lucide/svelte/icons/plug';
import RefreshCwIcon from '@lucide/svelte/icons/refresh-cw';
import XIcon from '@lucide/svelte/icons/x';
import { decodeBase64Key, getLastHost, isValidHost, normalizeHost } from '../core/session';
import { errorMessage } from '../core/ui';

let {
	busy = false,
	reconnect,
	oncancelreconnect,
	onconnect,
	ontrusteddevices
}: {
	busy?: boolean;
	reconnect: { host: string; username: string; countdown: number | null } | null;
	oncancelreconnect: () => void;
	onconnect: (host: string, username: string, key: Uint8Array) => Promise<void>;
	ontrusteddevices: () => void;
} = $props();
let host = $state(getLastHost());
let username = $state('');
let privateKey = $state('');
let showPrivateKey = $state(false);
let errors = $state<Record<string, string>>({});

// -----------------------------------------------------------------------------

const submit = async (): Promise<void> => {
	// Validate connection details and decode the private key before attempting a session.
	errors = {};
	if (!isValidHost(host)) {
		errors.host = 'Enter a hostname or IP address with an optional port.';
	}
	if (username.trim().length < 1 || username.trim().length > 255) {
		errors.username = 'User name must be 1 to 255 characters.';
	}
	let key: ArrayBuffer | null = null;
	// Normalize the host only after validation, then clear decoded key bytes once the attempt completes.
	try {
		key = decodeBase64Key(privateKey, 32, 'Private key');
	} catch (error) {
		errors.privateKey = errorMessage(error);
	}
	if (Object.keys(errors).length > 0 || !key) {
		if (key) {
			new Uint8Array(key).fill(0);
		}
		return;
	}
	// Drop the input string before any asynchronous work; the decoded bytes are wiped below.
	privateKey = '';
	try {
		await onconnect(normalizeHost(host), username.trim(), new Uint8Array(key));
	} finally {
		new Uint8Array(key).fill(0);
	}
};

const handleSubmit = (event: SubmitEvent): void => {
	// Keep browser form submission local while reusing the asynchronous connection workflow.
	event.preventDefault();
	void submit();
};

const openTrustedDevices = (): void => {
	ontrusteddevices();
};
</script>

<main class="flex h-full min-h-0 items-center overflow-y-auto p-4">
	<section class="card bg-surface-100-900 mx-auto w-full max-w-3xl space-y-4 p-4">
		{#if reconnect}
			<header>
				<h1 class="flex items-center gap-3 text-base font-semibold text-primary-600-400">
					<RefreshCwIcon class="shrink-0 text-primary-500" aria-hidden="true" />Reconnecting to device
				</h1>
			</header>
			<hr class="border-primary-600-400">
			<p>{reconnect.username} @ {reconnect.host}</p>
			<p role="status">{reconnect.countdown === null ? 'Connecting…' : `Retrying in ${reconnect.countdown} seconds…`}</p>
			<footer class="form-actions">
				<button class="btn preset-filled" type="button" onclick={oncancelreconnect}><XIcon /> Cancel</button>
			</footer>
		{:else}
			<header>
				<h1 class="flex items-center gap-3 text-base font-semibold text-primary-600-400">
					<PlugIcon class="shrink-0 text-primary-500" aria-hidden="true" />Connect to a lighting device
				</h1>
				<p class="mt-1 text-sm text-surface-600-400">Enter your device address and credentials to open a secure session.</p>
			</header>
			<hr class="border-primary-600-400">
			<form class="space-y-6" onsubmit={handleSubmit} novalidate>
				<div class="space-y-2">
					<label class="label"
						><span class="label-text">Device host</span>
						<input class="input" bind:value={host} placeholder="audiolight.local:80" disabled={busy} aria-invalid={!!errors.host}>
						{#if errors.host}
							<small class="text-error-600-400">{errors.host}</small>
						{/if}</label
					>
					<label class="label"
						><span class="label-text">User name</span>
						<input class="input" bind:value={username} autocomplete="username" disabled={busy} aria-invalid={!!errors.username}>
						{#if errors.username}
							<small class="text-error-600-400">{errors.username}</small>
						{/if}</label
					>
					<label class="label"
						><span class="label-text">Private key</span>
						<div class="relative">
							<input
								class="input !pr-12"
								type={showPrivateKey ? 'text' : 'password'}
								bind:value={privateKey}
								placeholder="Base64-encoded 32-byte key"
								autocomplete="off"
								disabled={busy}
								aria-invalid={!!errors.privateKey}
							>
							<button
								class="btn-icon absolute inset-y-0 right-0 my-auto mr-1"
								type="button"
								aria-label={showPrivateKey ? 'Hide private key' : 'Show private key'}
								disabled={busy}
								onclick={() => (showPrivateKey = !showPrivateKey)}
							>
								{#if showPrivateKey}
									<EyeOffIcon />
								{:else}
									<EyeIcon />
								{/if}
							</button>
						</div>
						{#if errors.privateKey}
							<small class="text-error-600-400">{errors.privateKey}</small>
						{/if}</label
					>
				</div>
				<footer class="form-actions">
					<div class="mr-auto">
						<button class="btn preset-filled-surface-500" type="button" onclick={openTrustedDevices}>
							<FingerprintIcon />
							Trusted devices
						</button>
					</div>
					<button class="btn preset-filled" type="submit" disabled={busy}><LogInIcon /> {busy ? 'Connecting…' : 'Connect'}</button>
				</footer>
			</form>
		{/if}
	</section>
</main>
