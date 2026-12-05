import { type InputBuffer, toDataView } from './buffer';

export const GPIO_NOT_CONNECTED = 0xff;
export const LIGHTING_TARGET_ALL = 'all' as const;
export const GPIO_MIN = 0;
export const GPIO_MAX = 127;
export const DMX_UNIVERSE_SIZE = 128;
export const DMX_MAX_FIXTURES = 16;
export const DMX_MAX_FIXTURE_TYPE_BYTES = 32;
export const DMX_MAX_FIXTURE_CHANNELS = 32;
export const WS281X_MAX_LEDS = 300;

const CONFIG_VERSION = 1;
const LIGHTING_MAX_COUNT = 2;
const DMX_DYNAMIC_COLORING_MIN = 0x0100;
const DMX_DYNAMIC_COLORING_MAX = 0x0110;

export type InputConfig = { resetGpio?: number; irGpio?: number };
export type DmxFixture = { type: string; startChannel: number; coloring: number[] };
export type DmxLightingConfig = { type: 'dmx'; txGpio: number; fixtures: DmxFixture[] };
export type Rgb5050LightingConfig = { type: 'rgb5050'; redGpio: number; greenGpio: number; blueGpio: number; activeLow: boolean };
export type Ws281xLightingConfig = { type: 'ws281x'; dataGpio: number; mirrorGpio?: number; ledCount: number };
export type LightingConfig = (DmxLightingConfig | Rgb5050LightingConfig | Ws281xLightingConfig)[];
export type LightingTarget = 0 | 1 | typeof LIGHTING_TARGET_ALL | undefined;
export type ConfigurationValidationSource = 'input' | 'lighting';

export class ConfigurationValidationError extends Error {
	public constructor(
		public readonly source: ConfigurationValidationSource,
		public readonly field: string,
		message: string
	) {
		super(message);
		this.name = 'ConfigurationValidationError';
	}
}

export const getConfigurationValidationErrors = (input?: InputConfig, lighting?: LightingConfig): ConfigurationValidationError[] => {
	const errors: ConfigurationValidationError[] = [];
	const usedGpios = new Map<number, { source: ConfigurationValidationSource; field: string; label: string }>();
	if (input !== undefined) {
		if (!isRecord(input)) {
			errors.push(new ConfigurationValidationError('input', 'configuration', 'Input configuration must be an object.'));
		} else {
			validateInputGpio(errors, usedGpios, 'resetGpio', input.resetGpio, 'Reset button GPIO');
			validateInputGpio(errors, usedGpios, 'irGpio', input.irGpio, 'IR receiver GPIO');
		}
	}
	if (lighting !== undefined) {
		if (!Array.isArray(lighting)) {
			errors.push(new ConfigurationValidationError('lighting', 'configuration', 'Lighting configuration must be an array.'));
		} else {
			if (lighting.length > LIGHTING_MAX_COUNT) {
				errors.push(
					new ConfigurationValidationError('lighting', 'configuration', `A device supports at most ${LIGHTING_MAX_COUNT} lighting outputs.`)
				);
			}
			if (lighting.filter((output) => output?.type === 'dmx').length > 1) {
				errors.push(new ConfigurationValidationError('lighting', 'configuration', 'A device supports at most one DMX output.'));
			}
			lighting.forEach((output, index) => {
				validateLightingOutput(errors, usedGpios, output, index);
			});
		}
	}
	return errors;
};

export const decodeInputConfig = (data: InputBuffer): InputConfig => {
	const reader = new Reader(data, 'Input configuration');
	if (reader.byte() !== CONFIG_VERSION) {
		throw new Error('Unsupported input configuration version');
	}
	const config = { resetGpio: decodeOptionalGpio(reader.byte()), irGpio: decodeOptionalGpio(reader.byte()) };
	reader.assertFinished();
	return config;
};

export const encodeInputConfig = (config: InputConfig): ArrayBuffer => {
	const errors = getConfigurationValidationErrors(config);
	throwFirst(errors);
	return Uint8Array.from([CONFIG_VERSION, encodeOptionalGpio(config.resetGpio), encodeOptionalGpio(config.irGpio)]).buffer;
};

export const decodeLightingConfig = (data: InputBuffer): LightingConfig => {
	const reader = new Reader(data, 'Lighting configuration');
	if (reader.byte() !== CONFIG_VERSION) {
		throw new Error('Unsupported lighting configuration version');
	}
	const count = reader.byte();
	if (count > LIGHTING_MAX_COUNT) {
		throw new Error('Lighting configuration has too many outputs');
	}
	const config: LightingConfig = [];
	for (let index = 0; index < count; index += 1) {
		const type = reader.byte();
		if (type === 1) {
			if (reader.uint16() !== DMX_UNIVERSE_SIZE) {
				throw new Error('Unsupported DMX universe size');
			}
			const txGpio = decodeLightingGpio(reader.byte());
			const fixtureCount = reader.byte();
			if (fixtureCount > DMX_MAX_FIXTURES) {
				throw new Error('DMX configuration has too many fixtures');
			}
			const fixtures: DmxFixture[] = [];
			for (let fixtureIndex = 0; fixtureIndex < fixtureCount; fixtureIndex += 1) {
				const fixtureType = reader.string(DMX_MAX_FIXTURE_TYPE_BYTES);
				const startChannel = reader.uint16();
				const channelCount = reader.byte();
				const coloring: number[] = [];
				for (let channel = 0; channel < channelCount; channel += 1) {
					coloring.push(reader.uint16());
				}
				fixtures.push({ type: fixtureType, startChannel, coloring });
			}
			config.push({ type: 'dmx', txGpio, fixtures });
		} else if (type === 2) {
			const redGpio = decodeLightingGpio(reader.byte());
			const greenGpio = decodeLightingGpio(reader.byte());
			const blueGpio = decodeLightingGpio(reader.byte());
			const activeLow = reader.byte();
			if (activeLow > 1) {
				throw new Error('RGB5050 configuration has an invalid activeLow value');
			}
			config.push({ type: 'rgb5050', redGpio, greenGpio, blueGpio, activeLow: activeLow === 1 });
		} else if (type === 3) {
			const dataGpio = decodeLightingGpio(reader.byte());
			const mirrorGpio = decodeOptionalGpio(reader.byte());
			const ledCount = reader.uint16();
			config.push({ type: 'ws281x', dataGpio, mirrorGpio, ledCount });
		} else {
			throw new Error('Lighting configuration contains an unsupported output type');
		}
	}
	reader.assertFinished();
	throwFirst(getConfigurationValidationErrors(undefined, config));
	return config;
};

export const encodeLightingConfig = (config: LightingConfig): ArrayBuffer => {
	throwFirst(getConfigurationValidationErrors(undefined, config));
	const bytes: number[] = [CONFIG_VERSION, config.length];
	for (const output of config) {
		if (output.type === 'dmx') {
			bytes.push(1);
			writeUint16(bytes, DMX_UNIVERSE_SIZE);
			bytes.push(output.txGpio, output.fixtures.length);
			for (const fixture of output.fixtures) {
				bytes.push(...new TextEncoder().encode(fixture.type), 0);
				writeUint16(bytes, fixture.startChannel);
				bytes.push(fixture.coloring.length);
				fixture.coloring.forEach((color) => {
					writeUint16(bytes, color);
				});
			}
		} else if (output.type === 'rgb5050') {
			bytes.push(2, output.redGpio, output.greenGpio, output.blueGpio, output.activeLow ? 1 : 0);
		} else {
			bytes.push(3, output.dataGpio, encodeOptionalGpio(output.mirrorGpio));
			writeUint16(bytes, output.ledCount);
		}
	}
	return Uint8Array.from(bytes).buffer;
};

export const encodeSetColor = (target: LightingTarget, red: number, green: number, blue: number): ArrayBuffer =>
	encodeColor(target, red, green, blue);
export const encodeFadeToColor = (target: LightingTarget, red: number, green: number, blue: number, milliseconds: number): ArrayBuffer => {
	const bytes = new Uint8Array(9);
	const view = new DataView(bytes.buffer);
	view.setUint8(0, encodeTarget(target));
	view.setUint16(1, uint16(red, 'Red'));
	view.setUint16(3, uint16(green, 'Green'));
	view.setUint16(5, uint16(blue, 'Blue'));
	view.setUint16(7, uint16(milliseconds, 'Fade duration'));
	return bytes.buffer;
};
export const encodeSetAndFadeToColor = (
	target: LightingTarget,
	startRed: number,
	startGreen: number,
	startBlue: number,
	endRed: number,
	endGreen: number,
	endBlue: number,
	milliseconds: number
): ArrayBuffer => {
	const bytes = new Uint8Array(15);
	const view = new DataView(bytes.buffer);
	view.setUint8(0, encodeTarget(target));
	[startRed, startGreen, startBlue, endRed, endGreen, endBlue, milliseconds].forEach((value, index) => {
		view.setUint16(1 + index * 2, uint16(value, 'Color or fade duration'));
	});
	return bytes.buffer;
};
export const encodeRawDmxChannels = (target: LightingTarget, startChannel: number, data: InputBuffer): ArrayBuffer => {
	const channels = toDataView(data, 'DMX channel data');
	if (
		channels.byteLength < 1 ||
		channels.byteLength > DMX_UNIVERSE_SIZE ||
		!Number.isInteger(startChannel) ||
		startChannel < 1 ||
		startChannel + channels.byteLength - 1 > DMX_UNIVERSE_SIZE
	) {
		throw new Error('Invalid DMX channel range');
	}
	const bytes = new Uint8Array(5 + channels.byteLength);
	const view = new DataView(bytes.buffer);
	view.setUint8(0, encodeTarget(target));
	view.setUint16(1, startChannel);
	view.setUint16(3, channels.byteLength);
	bytes.set(new Uint8Array(channels.buffer, channels.byteOffset, channels.byteLength), 5);
	return bytes.buffer;
};
export const encodeRawWs281xRgbData = (target: LightingTarget, firstLed: number, data: InputBuffer): ArrayBuffer => {
	const rgb = toDataView(data, 'WS281x RGB data');
	const ledCount = rgb.byteLength / 3;
	if (
		!Number.isInteger(firstLed) ||
		firstLed < 1 ||
		firstLed > 0xffff ||
		ledCount < 1 ||
		!Number.isInteger(ledCount) ||
		ledCount > WS281X_MAX_LEDS
	) {
		throw new Error('Invalid WS281x RGB data');
	}
	const bytes = new Uint8Array(5 + rgb.byteLength);
	const view = new DataView(bytes.buffer);
	view.setUint8(0, encodeTarget(target));
	view.setUint16(1, firstLed);
	view.setUint16(3, ledCount);
	bytes.set(new Uint8Array(rgb.buffer, rgb.byteOffset, rgb.byteLength), 5);
	return bytes.buffer;
};

class Reader {
	private readonly bytes: Uint8Array;
	private offset = 0;
	public constructor(
		data: InputBuffer,
		private readonly label: string
	) {
		const view = toDataView(data, label);
		this.bytes = new Uint8Array(view.buffer, view.byteOffset, view.byteLength);
	}
	public byte(): number {
		this.require(1);
		return this.bytes[this.offset++];
	}
	public uint16(): number {
		this.require(2);
		const value = (this.bytes[this.offset] << 8) | this.bytes[this.offset + 1];
		this.offset += 2;
		return value;
	}
	public string(maxBytes: number): string {
		const start = this.offset;
		while (this.offset < this.bytes.length && this.bytes[this.offset] !== 0) {
			this.offset += 1;
			if (this.offset - start > maxBytes) {
				throw new Error(`${this.label} string is too long`);
			}
		}
		if (this.offset === this.bytes.length) {
			throw new Error(`${this.label} contains an unterminated string`);
		}
		const value = new TextDecoder('utf-8', { fatal: true }).decode(this.bytes.slice(start, this.offset));
		this.offset += 1;
		return value;
	}
	public assertFinished(): void {
		if (this.offset !== this.bytes.length) {
			throw new Error(`${this.label} contains trailing data`);
		}
	}
	private require(size: number): void {
		if (this.offset + size > this.bytes.length) {
			throw new Error(`${this.label} is truncated`);
		}
	}
}

const validateInputGpio = (
	errors: ConfigurationValidationError[],
	usedGpios: Map<number, { source: ConfigurationValidationSource; field: string; label: string }>,
	field: keyof InputConfig,
	gpio: unknown,
	label: string
): void => {
	if (gpio === undefined) {
		return;
	}
	claimGpio(errors, usedGpios, 'input', field, gpio, label);
};
const validateLightingOutput = (
	errors: ConfigurationValidationError[],
	usedGpios: Map<number, { source: ConfigurationValidationSource; field: string; label: string }>,
	output: unknown,
	index: number
): void => {
	const base = `outputs.${index}`;
	if (!isRecord(output) || typeof output.type !== 'string') {
		errors.push(new ConfigurationValidationError('lighting', base, 'Lighting output must be an object.'));
		return;
	}
	if (output.type === 'dmx') {
		claimGpio(errors, usedGpios, 'lighting', `${base}.txGpio`, output.txGpio, `DMX output ${index + 1}`);
		if (!Array.isArray(output.fixtures)) {
			errors.push(new ConfigurationValidationError('lighting', `${base}.fixtures`, 'DMX fixtures must be an array.'));
			return;
		}
		if (output.fixtures.length > DMX_MAX_FIXTURES) {
			errors.push(new ConfigurationValidationError('lighting', `${base}.fixtures`, `DMX supports at most ${DMX_MAX_FIXTURES} fixtures.`));
		}
		const usedChannels = new Set<number>();
		output.fixtures.forEach((fixture, fixtureIndex) => {
			validateFixture(errors, usedChannels, fixture, `${base}.fixtures.${fixtureIndex}`, fixtureIndex);
		});
	} else if (output.type === 'rgb5050') {
		claimGpio(errors, usedGpios, 'lighting', `${base}.redGpio`, output.redGpio, `RGB5050 output ${index + 1}`);
		claimGpio(errors, usedGpios, 'lighting', `${base}.greenGpio`, output.greenGpio, `RGB5050 output ${index + 1}`);
		claimGpio(errors, usedGpios, 'lighting', `${base}.blueGpio`, output.blueGpio, `RGB5050 output ${index + 1}`);
		if (typeof output.activeLow !== 'boolean') {
			errors.push(new ConfigurationValidationError('lighting', `${base}.activeLow`, 'RGB5050 active-low must be true or false.'));
		}
	} else if (output.type === 'ws281x') {
		claimGpio(errors, usedGpios, 'lighting', `${base}.dataGpio`, output.dataGpio, `WS281x output ${index + 1}`);
		if (output.mirrorGpio !== undefined) {
			claimGpio(errors, usedGpios, 'lighting', `${base}.mirrorGpio`, output.mirrorGpio, `WS281x output ${index + 1}`);
		}
		if (!integerInRange(output.ledCount, 1, WS281X_MAX_LEDS)) {
			errors.push(
				new ConfigurationValidationError('lighting', `${base}.ledCount`, `WS281x LED count must be between 1 and ${WS281X_MAX_LEDS}.`)
			);
		}
	} else {
		errors.push(new ConfigurationValidationError('lighting', `${base}.type`, 'Lighting output type is unsupported.'));
	}
};
const validateFixture = (
	errors: ConfigurationValidationError[],
	usedChannels: Set<number>,
	fixture: unknown,
	prefix: string,
	index: number
): void => {
	if (!isRecord(fixture)) {
		errors.push(new ConfigurationValidationError('lighting', prefix, 'DMX fixture must be an object.'));
		return;
	}
	if (
		typeof fixture.type !== 'string' ||
		fixture.type.includes('\0') ||
		new TextEncoder().encode(fixture.type).byteLength < 1 ||
		new TextEncoder().encode(fixture.type).byteLength > DMX_MAX_FIXTURE_TYPE_BYTES
	) {
		errors.push(
			new ConfigurationValidationError(
				'lighting',
				`${prefix}.type`,
				`Fixture ${index + 1} needs a type name between 1 and ${DMX_MAX_FIXTURE_TYPE_BYTES} bytes.`
			)
		);
	}
	if (!integerInRange(fixture.startChannel, 1, DMX_UNIVERSE_SIZE)) {
		errors.push(
			new ConfigurationValidationError(
				'lighting',
				`${prefix}.startChannel`,
				`Fixture ${index + 1} start channel must be between 1 and ${DMX_UNIVERSE_SIZE}.`
			)
		);
	}
	if (!Array.isArray(fixture.coloring) || fixture.coloring.length < 1 || fixture.coloring.length > DMX_MAX_FIXTURE_CHANNELS) {
		errors.push(
			new ConfigurationValidationError(
				'lighting',
				`${prefix}.coloring`,
				`Fixture ${index + 1} must have 1 to ${DMX_MAX_FIXTURE_CHANNELS} channels.`
			)
		);
		return;
	}
	if (typeof fixture.startChannel === 'number' && fixture.startChannel + fixture.coloring.length - 1 > DMX_UNIVERSE_SIZE) {
		errors.push(
			new ConfigurationValidationError(
				'lighting',
				`${prefix}.startChannel`,
				`Fixture ${index + 1} extends beyond DMX channel ${DMX_UNIVERSE_SIZE}.`
			)
		);
	}
	fixture.coloring.forEach((color, channel) => {
		const field = `${prefix}.coloring.${channel}`;
		if (!Number.isInteger(color) || color < 0 || (color > 0xff && (color < DMX_DYNAMIC_COLORING_MIN || color > DMX_DYNAMIC_COLORING_MAX))) {
			errors.push(
				new ConfigurationValidationError(
					'lighting',
					field,
					'DMX channel must be a fixed value from 0 to 255 or a supported dynamic channel.'
				)
			);
		}
		const channelNumber = Number(fixture.startChannel) + channel;
		if (usedChannels.has(channelNumber)) {
			errors.push(new ConfigurationValidationError('lighting', field, `DMX channel ${channelNumber} is used by more than one fixture.`));
		} else {
			usedChannels.add(channelNumber);
		}
	});
};
const claimGpio = (
	errors: ConfigurationValidationError[],
	usedGpios: Map<number, { source: ConfigurationValidationSource; field: string; label: string }>,
	source: ConfigurationValidationSource,
	field: string,
	gpio: unknown,
	label: string
): void => {
	if (!integerInRange(gpio, GPIO_MIN, GPIO_MAX)) {
		errors.push(new ConfigurationValidationError(source, field, `GPIO pin must be between ${GPIO_MIN} and ${GPIO_MAX}.`));
		return;
	}
	const owner = usedGpios.get(gpio);
	if (owner) {
		errors.push(new ConfigurationValidationError(source, field, `GPIO ${gpio} is already assigned to ${owner.label}.`));
		errors.push(new ConfigurationValidationError(owner.source, owner.field, `GPIO ${gpio} is already assigned to ${label}.`));
		return;
	}
	usedGpios.set(gpio, { source, field, label });
};
const isRecord = (value: unknown): value is Record<string, unknown> => typeof value === 'object' && value !== null;
const integerInRange = (value: unknown, min: number, max: number): value is number =>
	typeof value === 'number' && Number.isInteger(value) && value >= min && value <= max;
const decodeOptionalGpio = (value: number): number | undefined => (value === GPIO_NOT_CONNECTED ? undefined : decodeLightingGpio(value));
const decodeLightingGpio = (value: number): number => {
	if (!integerInRange(value, GPIO_MIN, GPIO_MAX)) {
		throw new Error('Invalid lighting GPIO');
	}
	return value;
};
const encodeOptionalGpio = (value: unknown): number => (value === undefined ? GPIO_NOT_CONNECTED : decodeLightingGpio(value as number));
const writeUint16 = (bytes: number[], value: number): void => {
	bytes.push((value >>> 8) & 0xff, value & 0xff);
};
const throwFirst = (errors: ConfigurationValidationError[]): void => {
	if (errors.length > 0) {
		throw errors[0];
	}
};
const uint16 = (value: number, label: string): number => {
	if (!integerInRange(value, 0, 0xffff)) {
		throw new Error(`${label} must be an unsigned 16-bit integer`);
	}
	return value;
};
const encodeTarget = (target: LightingTarget): number => {
	if (target === undefined || target === LIGHTING_TARGET_ALL) {
		return 0xff;
	}
	if (target === 0 || target === 1) {
		return target;
	}
	throw new Error('Invalid lighting target');
};
const encodeColor = (target: LightingTarget, red: number, green: number, blue: number): ArrayBuffer => {
	const bytes = new Uint8Array(7);
	const view = new DataView(bytes.buffer);
	view.setUint8(0, encodeTarget(target));
	view.setUint16(1, uint16(red, 'Red'));
	view.setUint16(3, uint16(green, 'Green'));
	view.setUint16(5, uint16(blue, 'Blue'));
	return bytes.buffer;
};
