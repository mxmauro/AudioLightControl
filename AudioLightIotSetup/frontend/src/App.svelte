<script lang="ts">
import type { Client } from '@mxmauro/iot-comm.js';
import { createToaster, LocaleProvider, Toast } from '@skeletonlabs/skeleton-svelte';
import { Events, Window } from '@wailsio/runtime';
import { onMount } from 'svelte';
import { CloseControlService } from './bindings/AudioLightIotSetup/app';
import FingerprintDialog from './components/FingerprintDialog.svelte';
import TopBar from './components/TopBar.svelte';
import WorkspaceShell, { type View } from './components/WorkspaceShell.svelte';
import { AudioLightClient, type InputConfig, type LightingConfig } from './core/audiolight/client';
import { protectKey, unprotectKey } from './core/memory-protection';
import { monitorConnection, retryCompatibility, waitForReconnect } from './core/reconnect';
import { checkDeviceCompatibility, connectClient, type DeviceInfo, getDeviceInfo, probeDeviceAvailability } from './core/session';
import { errorNotice, type Notice } from './core/ui';
import ChangeCredentialsPage from './pages/ChangeCredentialsPage.svelte';
import ConnectionPage from './pages/ConnectionPage.svelte';
import CreateUserPage from './pages/CreateUserPage.svelte';
import DeleteUserPage from './pages/DeleteUserPage.svelte';
import DmxFixturesEditorPage from './pages/DmxFixturesEditorPage.svelte';
import FirmwareUpgradePage from './pages/FirmwareUpgradePage.svelte';
import HostnamePage from './pages/HostnamePage.svelte';
import InputConfigurationPage from './pages/InputConfigurationPage.svelte';
import LightingConfigurationPage from './pages/LightingConfigurationPage.svelte';
import ResetUserCredentialsPage from './pages/ResetUserCredentialsPage.svelte';
import TrustedDevicesPage from './pages/TrustedDevicesPage.svelte';

// -----------------------------------------------------------------------------

type LeaveGuard = () => Promise<boolean>;

// -----------------------------------------------------------------------------

const toaster = createToaster({ placement: 'bottom-end', duration: 5000 });

let client = $state<Client | null>(null);
let audioLightClient = $state<AudioLightClient | null>(null);
let disconnectingClient = $state<Client | null>(null);
let activeView = $state<View>('lighting');
let busy = $state(false);
let firmwareUploading = $state(false);
let isAdministrator = $state(false);
let inputConfiguration = $state<InputConfig | null>(null);
let lightingConfiguration = $state<LightingConfig | null>(null);
let connectedDevice = $state<{ host: string; info: DeviceInfo } | null>(null);
let fingerprintRequest = $state<{ fingerprint: string; changed: boolean; resolve: (accepted: boolean) => void } | null>(null);
let connectionView = $state<'connect' | 'trusted-devices'>('connect');
let leaveGuard = $state<LeaveGuard | null>(null);
let reconnect = $state<{ host: string; username: string; countdown: number | null } | null>(null);
let reconnectController: AbortController | null = null;
let reconnectCredentials: { host: string; username: string; key: Uint8Array } | null = null;
let monitorController: AbortController | null = null;

// -----------------------------------------------------------------------------

const confirmFingerprint = (fingerprint: string, changed: boolean): Promise<boolean> => {
	return new Promise((resolve) => (fingerprintRequest = { fingerprint, changed, resolve }));
};

const readConfiguration = async (activeClient: AudioLightClient): Promise<{ input: InputConfig; lighting: LightingConfig }> => {
	const [input, lighting] = await Promise.all([activeClient.getInputConfigCommand(), activeClient.getLightingConfigCommand()]);
	return { input, lighting };
};

const refreshConfiguration = async (): Promise<void> => {
	if (!client) {
		throw new Error('No active device session.');
	}
	const activeClient = client;
	if (!audioLightClient) {
		throw new Error('No active AudioLight device session.');
	}
	const activeAudioLightClient = audioLightClient;
	const configuration = await readConfiguration(activeAudioLightClient);
	if (client === activeClient && audioLightClient === activeAudioLightClient) {
		inputConfiguration = configuration.input;
		lightingConfiguration = configuration.lighting;
	}
};

const finishFingerprint = (accepted: boolean): void => {
	fingerprintRequest?.resolve(accepted);
	fingerprintRequest = null;
};

const showNotice = (nextNotice: Notice): void => {
	toaster.create({
		description: nextNotice.fingerprint ? `${nextNotice.message}\n${nextNotice.fingerprint}` : nextNotice.message,
		type: nextNotice.tone,
		closable: true
	});
};

const registerLeaveGuard = (guard: LeaveGuard): (() => void) => {
	// Keep only the active page's guard so navigation checks the page that is about to unmount.
	leaveGuard = guard;
	return () => {
		if (leaveGuard === guard) {
			leaveGuard = null;
		}
	};
};

const canLeave = async (): Promise<boolean> => {
	return (await leaveGuard?.()) ?? true;
};

const navigate = async (view: View): Promise<void> => {
	// Ask the current view before replacing it with another workspace page.
	if (view === activeView || !(await canLeave())) {
		return;
	}
	activeView = view;
};

const requestClose = async (): Promise<void> => {
	// Permit the single native close only after the active page has approved it.
	if (await canLeave()) {
		cancelReconnect();
		await CloseControlService.AllowClose();
		await Window.Close();
	}
};

const clearReconnectCredentials = (): void => {
	reconnectCredentials?.key.fill(0);
	reconnectCredentials = null;
};

const stopMonitoring = (): void => {
	monitorController?.abort();
	monitorController = null;
};

const clearSession = (activeClient: Client): boolean => {
	// Ignore late close events from a previous session after a new client has connected.
	if (client !== activeClient) {
		return false;
	}
	stopMonitoring();
	client = null;
	audioLightClient = null;
	isAdministrator = false;
	inputConfiguration = null;
	lightingConfiguration = null;
	connectedDevice = null;
	return true;
};

const connectAfterCompatibility = async (host: string, username: string, privateKey: Uint8Array, signal?: AbortSignal): Promise<void> => {
	// Publish the session only after device information and both configurations have loaded.
	const info = await getDeviceInfo(host, signal);
	signal?.throwIfAborted();
	const nextClient = await connectClient(host, username, privateKey, confirmFingerprint, signal);
	const nextAudioLightClient = new AudioLightClient(nextClient);
	const closeOnAbort = (): void => {
		void nextClient.close().catch(() => {});
	};
	signal?.addEventListener('abort', closeOnAbort, { once: true });
	let configuration: { input: InputConfig; lighting: LightingConfig };
	try {
		signal?.throwIfAborted();
		configuration = await readConfiguration(nextAudioLightClient);
		signal?.throwIfAborted();
	} catch (error) {
		try {
			await nextClient.close();
		} catch {
			/* A failed read can close the temporary session. */
		}
		throw error;
	} finally {
		signal?.removeEventListener('abort', closeOnAbort);
	}
	client = nextClient;
	audioLightClient = nextAudioLightClient;
	isAdministrator = nextClient.isAdmin;
	inputConfiguration = configuration.input;
	lightingConfiguration = configuration.lighting;
	connectedDevice = { host, info };
	nextClient.on('close', (event) => {
		if (clearSession(nextClient)) {
			if (disconnectingClient !== nextClient) {
				showNotice({ tone: 'error', message: `Connection closed${event.reason ? `: ${event.reason}` : '.'}` });
				if (reconnectCredentials) {
					startReconnect();
				}
			}
		}
	});
	const monitor = new AbortController();
	monitorController = monitor;
	// Pause probes during reboot and firmware upload, when the device may not respond normally.
	void monitorConnection(
		(probeSignal) => probeDeviceAvailability(host, probeSignal),
		monitor.signal,
		() => busy || firmwareUploading || disconnectingClient === nextClient,
		() => {
			if (clearSession(nextClient)) {
				showNotice({ tone: 'error', message: 'Connection to the device was lost.' });
				void nextClient.close().catch(() => {});
				startReconnect();
			}
		}
	);
	if (nextClient.mustChangeCredentials) {
		activeView = 'change-credentials';
	} else {
		activeView = isAdministrator ? 'lighting' : 'change-credentials';
	}
};

const connect = async (host: string, username: string, privateKey: Uint8Array): Promise<void> => {
	// A protection failure disables reconnect but must not prevent an otherwise valid login.
	busy = true;
	let encrypted: Uint8Array | null = null;
	let protectionFailed = false;
	try {
		try {
			encrypted = await protectKey(privateKey);
		} catch {
			protectionFailed = true;
		}
		await checkDeviceCompatibility(host);
		await connectAfterCompatibility(host, username, privateKey);
		clearReconnectCredentials();
		if (encrypted) {
			reconnectCredentials = { host, username, key: encrypted };
			encrypted = null;
		} else if (protectionFailed) {
			showNotice({ tone: 'error', message: 'Automatic reconnection is unavailable because session credentials could not be protected.' });
		}
	} catch (error) {
		showNotice(errorNotice(error));
	} finally {
		encrypted?.fill(0);
		busy = false;
	}
};

const cancelReconnect = (): void => {
	// Resolve any fingerprint prompt before discarding the protected session credentials.
	reconnectController?.abort();
	reconnectController = null;
	finishFingerprint(false);
	reconnect = null;
	clearReconnectCredentials();
};

const startReconnect = (afterReboot = false): void => {
	// Keep one reconnect attempt active and retain the encrypted key only for its session.
	const credentials = reconnectCredentials;
	if (!credentials || reconnectController) {
		return;
	}
	const controller = new AbortController();
	reconnectController = controller;
	connectionView = 'connect';
	reconnect = { host: credentials.host, username: credentials.username, countdown: null };
	void (async () => {
		try {
			if (afterReboot) {
				await waitForReconnect(controller.signal, (countdown) => {
					if (reconnect) {
						reconnect.countdown = countdown;
					}
				});
			}
			await retryCompatibility(
				() => checkDeviceCompatibility(credentials.host, controller.signal),
				controller.signal,
				(countdown) => {
					if (reconnect) {
						reconnect.countdown = countdown;
					}
				}
			);
			const key = await unprotectKey(credentials.key, controller.signal);
			// The decrypted key is needed only for this connection attempt.
			try {
				await connectAfterCompatibility(credentials.host, credentials.username, key, controller.signal);
			} finally {
				key.fill(0);
			}
		} catch (error) {
			if (!controller.signal.aborted) {
				clearReconnectCredentials();
				showNotice(errorNotice(error));
			}
		} finally {
			if (reconnectController === controller) {
				reconnectController = null;
				reconnect = null;
			}
		}
	})();
};

const reconnectAfterReboot = (): void => {
	// Replace an in-flight attempt so the device has time to begin its scheduled reboot.
	if (reconnectController) {
		reconnectController.abort();
		reconnectController = null;
		finishFingerprint(false);
		reconnect = null;
	}
	startReconnect(true);
};

const disconnect = async (): Promise<void> => {
	// Close the active session and return the workspace to its connection state.
	if (!client || firmwareUploading) {
		return;
	}
	const activeClient = client;
	busy = true;
	disconnectingClient = activeClient;
	try {
		await activeClient.close();
		clearSession(activeClient);
		clearReconnectCredentials();
		showNotice({ tone: 'info', message: 'Disconnected from device.' });
	} catch (error) {
		showNotice(errorNotice(error));
	} finally {
		if (disconnectingClient === activeClient) {
			disconnectingClient = null;
		}
		busy = false;
	}
};

const reboot = async (): Promise<void> => {
	if (!client || !(await canLeave())) {
		return;
	}
	const activeClient = client;
	busy = true;
	disconnectingClient = activeClient;
	try {
		await activeClient.rebootCommand();
		clearSession(activeClient);
		void activeClient.close().catch(() => {});
		reconnectAfterReboot();
		showNotice({
			tone: 'info',
			message: reconnectCredentials ? 'Device is rebooting. Reconnecting…' : 'Device is rebooting. Reconnect when it is available.'
		});
	} catch (error) {
		showNotice(errorNotice(error));
		if (!client && reconnectCredentials) {
			startReconnect();
		}
	} finally {
		if (disconnectingClient === activeClient) {
			disconnectingClient = null;
		}
		busy = false;
	}
};

const completeFirmwareUpgrade = async (activeClient: Client): Promise<void> => {
	// The device may restart after accepting its image, so leave the workspace even if its close request cannot complete.
	disconnectingClient = activeClient;
	try {
		clearSession(activeClient);
		void activeClient.close().catch(() => {});
		if (!client) {
			reconnectAfterReboot();
		}
	} finally {
		if (disconnectingClient === activeClient) {
			disconnectingClient = null;
		}
	}
};

onMount(() => {
	// Wails asks the frontend to resolve pending edits before allowing native window closure.
	return Events.On('app:close-requested', () => void requestClose());
});
</script>

<LocaleProvider locale="en-US">
	<TopBar />

	<div class="h-screen overflow-hidden pt-14">
		{#if !client}
			{#if connectionView === 'connect'}
				<ConnectionPage
					{busy}
					{reconnect}
					oncancelreconnect={cancelReconnect}
					onconnect={connect}
					ontrusteddevices={() => (connectionView = 'trusted-devices')}
				/>
			{:else}
				<TrustedDevicesPage onback={() => (connectionView = 'connect')} />
			{/if}
		{:else if connectedDevice}
			<WorkspaceShell
				{client}
				deviceName={connectedDevice.info.device}
				deviceHost={connectedDevice.host}
				{activeView}
				{isAdministrator}
				busy={busy || firmwareUploading}
				onnavigate={(view) => void navigate(view)}
				onlogout={() => void disconnect()}
				onreboot={() => void reboot()}
			>
				{#if client.mustChangeCredentials}
					<p class="rounded preset-filled-warning-500 p-3" role="alert">
						This account must change its credentials before other device actions are available.
					</p>
				{/if}
				{#if activeView === 'input' && audioLightClient && inputConfiguration && lightingConfiguration}
					<InputConfigurationPage
						client={audioLightClient}
						{inputConfiguration}
						{lightingConfiguration}
						gpio={connectedDevice.info.gpio}
						onconfigurationchange={(configuration) => (inputConfiguration = configuration)}
						onrefresh={refreshConfiguration}
						onnotice={showNotice}
						{registerLeaveGuard}
					/>
				{:else if activeView === 'lighting' && audioLightClient && inputConfiguration && lightingConfiguration}
					<LightingConfigurationPage
						client={audioLightClient}
						{inputConfiguration}
						{lightingConfiguration}
						gpio={connectedDevice.info.gpio}
						onconfigurationchange={(configuration) => (lightingConfiguration = configuration)}
						onrefresh={refreshConfiguration}
						onnotice={showNotice}
						{registerLeaveGuard}
					/>
				{:else if activeView === 'dmx-fixtures'}
					<DmxFixturesEditorPage onnotice={showNotice} {registerLeaveGuard} />
				{:else if activeView === 'hostname' && audioLightClient}
					<HostnamePage client={audioLightClient} onnotice={showNotice} />
				{:else if activeView === 'firmware-upgrade'}
					<FirmwareUpgradePage
						{client}
						onnotice={showNotice}
						oncomplete={completeFirmwareUpgrade}
						onuploadingchange={(uploading) => (firmwareUploading = uploading)}
						{registerLeaveGuard}
					/>
				{:else if activeView === 'create-user'}
					<CreateUserPage {client} onnotice={showNotice} />
				{:else if activeView === 'delete-user'}
					<DeleteUserPage {client} onnotice={showNotice} />
				{:else if activeView === 'reset-user'}
					<ResetUserCredentialsPage {client} onnotice={showNotice} />
				{:else}
					<ChangeCredentialsPage {client} onnotice={showNotice} />
				{/if}
			</WorkspaceShell>
		{/if}
	</div>

	<Toast.Group {toaster} class="fixed right-4 bottom-4 z-50 flex w-[min(22rem,calc(100vw-2rem))] flex-col gap-3">
		{#snippet children(toast)}
			<Toast {toast} class="w-full rounded preset-filled-surface-700 px-3 py-2 shadow-xl">
				<div class="grid w-full grid-cols-[minmax(0,1fr)_auto] items-center gap-2">
					<Toast.Description class="min-w-0 whitespace-pre-line text-sm leading-5">{toast.description}</Toast.Description>
					<Toast.CloseTrigger class="btn-icon-sm justify-self-end" aria-label="Dismiss notification" />
				</div>
			</Toast>
		{/snippet}
	</Toast.Group>
</LocaleProvider>

{#if fingerprintRequest}
	<FingerprintDialog
		fingerprint={fingerprintRequest.fingerprint}
		changed={fingerprintRequest.changed}
		oncancel={() => finishFingerprint(false)}
		ontrust={() => finishFingerprint(true)}
	/>
{/if}
