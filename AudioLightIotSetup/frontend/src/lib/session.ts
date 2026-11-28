import { Client } from '@mxmauro/iot-comm.js';

const LAST_HOST_KEY = 'audiolight.setup.last-host';
const TRUSTED_FINGERPRINTS_KEY = 'audiolight.setup.trusted-fingerprints';
const MINIMUM_SUPPORTED_FIRMWARE_VERSION = 'v0.2.0';
const SEMANTIC_VERSION_PATTERN =
	/^(?:v)?(0|[1-9]\d*)\.(0|[1-9]\d*)\.(0|[1-9]\d*)(?:-([0-9A-Za-z-]+(?:\.[0-9A-Za-z-]+)*))?(?:\+[0-9A-Za-z-]+(?:\.[0-9A-Za-z-]+)*)?$/;

// -----------------------------------------------------------------------------

export type TrustedDevice = {
	host: string;
	fingerprint: string;
	trusted: boolean;
};

type StoredDevice = {
	fingerprint: string;
	trusted: boolean;
};

type SemanticVersion = {
	major: number;
	minor: number;
	patch: number;
	prerelease: string[];
};

// -----------------------------------------------------------------------------

export const getLastHost = (): string => {
	return localStorage.getItem(LAST_HOST_KEY) ?? '';
};

export const isValidHost = (value: string): boolean => {
	// Accept only a hostname-style URL without credentials, paths, queries, or fragments.
	try {
		const url = new URL(`http://${value.trim()}`);
		return !url.username && !url.password && url.pathname === '/' && !url.search && !url.hash && !!url.hostname;
	} catch {
		return false;
	}
};

export const normalizeHost = (value: string): string => {
	if (!isValidHost(value)) {
		throw new Error('Invalid device host.');
	}
	return new URL(`http://${value.trim()}`).host;
};

export const decodeBase64Key = (value: string, expectedLength: number, label: string): ArrayBuffer => {
	// Decode and size-check imported key material before it is handed to the connection client.
	try {
		const normalized = value.trim();
		const binary = atob(normalized);
		const bytes = Uint8Array.from(binary, (character) => character.charCodeAt(0));
		if (bytes.byteLength !== expectedLength) {
			throw new Error();
		}
		return bytes.buffer;
	} catch {
		throw new Error(`${label} must be a valid Base64 value with ${expectedLength} bytes.`);
	}
};

export const checkDeviceCompatibility = async (host: string): Promise<void> => {
	// Reject incompatible devices before an authenticated WebSocket connection is attempted.
	if (!isValidHost(host)) {
		throw new Error('Unable to verify AudioLightNode firmware. Check the device host and try again.');
	}
	try {
		const versionResponse = await Client.getDeviceVersion(host);
		const version = versionResponse && parseSemanticVersion(versionResponse.version);
		if (!versionResponse || !version || versionResponse.project !== 'AudioLightNode') {
			throw new Error('Invalid version endpoint response.');
		}
		const minimumVersion = parseSemanticVersion(MINIMUM_SUPPORTED_FIRMWARE_VERSION);
		if (!minimumVersion) {
			throw new Error('Invalid minimum firmware version.');
		}
		if (compareSemanticVersions(version, minimumVersion) < 0) {
			throw new Error('Firmware v0.2.0 or later is required.');
		}
	} catch {
		throw new Error('Unable to verify AudioLightNode firmware. Check that the selected host is an AudioLightNode and try again.');
	}
};

export const getTrustedDevices = (): TrustedDevice[] => {
	// Convert persisted fingerprints to display records in a stable hostname order.
	return Object.entries(getStoredDevices())
		.map(([host, device]) => ({ host, fingerprint: device.fingerprint, trusted: device.trusted }))
		.sort((left, right) => left.host.localeCompare(right.host));
};

export const forgetTrustedFingerprint = (host: string): void => {
	const devices = getStoredDevices();
	delete devices[host];
	localStorage.setItem(TRUSTED_FINGERPRINTS_KEY, JSON.stringify(devices));
};

export const connectClient = async (
	host: string,
	username: string,
	privateKey: ArrayBuffer,
	confirmFingerprint: (fingerprint: string, changed: boolean) => Promise<boolean>
): Promise<Client> => {
	// Ask before trusting changed fingerprints and persist the resulting trust decision.
	const client = new Client();
	await client.connect({
		hostname: host,
		username,
		privateKey,
		verifyServerFingerprint: async (fingerprint) => {
			const stored = getStoredDevices()[host];
			if (stored?.fingerprint === fingerprint) {
				return stored.trusted;
			}
			const accepted = await confirmFingerprint(fingerprint, !!stored);
			saveFingerprintStatus(host, fingerprint, accepted);
			return accepted;
		}
	});
	localStorage.setItem(LAST_HOST_KEY, host);
	return client;
};

// -----------------------------------------------------------------------------

const getStoredDevices = (): Record<string, StoredDevice> => {
	// Parse trusted-device storage defensively, including the legacy string-only entry format.
	try {
		const saved = JSON.parse(localStorage.getItem(TRUSTED_FINGERPRINTS_KEY) ?? '{}');
		if (typeof saved !== 'object' || saved === null) {
			return {};
		}
		// Retain only structurally valid records so corrupt browser storage never reaches the client.
		return Object.fromEntries(
			Object.entries(saved).flatMap(([host, entry]) => {
				if (typeof entry === 'string') {
					return [[host, { fingerprint: entry, trusted: true }]];
				}
				if (
					typeof entry === 'object' &&
					entry !== null &&
					'fingerprint' in entry &&
					'trusted' in entry &&
					typeof entry.fingerprint === 'string' &&
					typeof entry.trusted === 'boolean'
				) {
					return [[host, { fingerprint: entry.fingerprint, trusted: entry.trusted }]];
				}
				return [];
			})
		);
	} catch {
		return {};
	}
};

const saveFingerprintStatus = (host: string, fingerprint: string, trusted: boolean): void => {
	// Replace the host's stored decision after the user evaluates a server fingerprint.
	const devices = getStoredDevices();
	devices[host] = { fingerprint, trusted };
	localStorage.setItem(TRUSTED_FINGERPRINTS_KEY, JSON.stringify(devices));
};

const parseSemanticVersion = (value: string): SemanticVersion | null => {
	const match = SEMANTIC_VERSION_PATTERN.exec(value);
	const prerelease = match?.[4]?.split('.') ?? [];
	if (
		!match ||
		match.slice(1, 4).some((part) => part.length > 9) ||
		prerelease.some((identifier) => /^\d+$/.test(identifier) && identifier.length > 1 && identifier.startsWith('0'))
	) {
		return null;
	}
	return {
		major: Number(match[1]),
		minor: Number(match[2]),
		patch: Number(match[3]),
		prerelease
	};
};

const compareSemanticVersions = (left: SemanticVersion, right: SemanticVersion): number => {
	for (const field of ['major', 'minor', 'patch'] as const) {
		if (left[field] !== right[field]) {
			return left[field] < right[field] ? -1 : 1;
		}
	}
	if (left.prerelease.length === 0 || right.prerelease.length === 0) {
		if (left.prerelease.length === right.prerelease.length) {
			return 0;
		}
		return left.prerelease.length === 0 ? 1 : -1;
	}
	for (let index = 0; index < Math.min(left.prerelease.length, right.prerelease.length); index += 1) {
		const result = comparePrereleaseIdentifier(left.prerelease[index], right.prerelease[index]);
		if (result !== 0) {
			return result;
		}
	}
	if (left.prerelease.length === right.prerelease.length) {
		return 0;
	}
	return left.prerelease.length < right.prerelease.length ? -1 : 1;
};

const comparePrereleaseIdentifier = (left: string, right: string): number => {
	if (left === right) {
		return 0;
	}
	const leftIsNumeric = /^\d+$/.test(left);
	const rightIsNumeric = /^\d+$/.test(right);
	if (leftIsNumeric && rightIsNumeric) {
		return Number(left) < Number(right) ? -1 : 1;
	}
	if (leftIsNumeric || rightIsNumeric) {
		return leftIsNumeric ? -1 : 1;
	}
	return left < right ? -1 : 1;
};
