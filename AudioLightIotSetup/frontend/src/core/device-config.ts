import {
	GPIO_MAX,
	GPIO_MIN,
	getConfigurationValidationErrors,
	type InputConfig,
	type LightingConfig,
	type DmxFixture as ProtocolDmxFixture,
	type Rgb5050LightingConfig,
	type Ws281xLightingConfig
} from './audiolight/client';
import type { DeviceInfo } from './session';

const DMX_SPECIAL_CHANNEL_ENTRIES = [
	['Dimmer', 0x0100],
	['Dimmer.Fine', 0x0101],
	['Color.Red', 0x0102],
	['Color.Red16', 0x0103],
	['Color.Green', 0x0104],
	['Color.Green16', 0x0105],
	['Color.Blue', 0x0106],
	['Color.Blue16', 0x0107],
	['Color.White', 0x0108],
	['Color.White16', 0x0109],
	['Color.UV', 0x010a],
	['Color.UV16', 0x010b],
	['Pan', 0x010c],
	['Pan.Fine', 0x010d],
	['Tilt', 0x010e],
	['Tilt.Fine', 0x010f],
	['Strobe', 0x0110]
] as const;

export { GPIO_MAX, GPIO_MIN };
export type DmxSpecialChannel = (typeof DMX_SPECIAL_CHANNEL_ENTRIES)[number][0];
export type DmxColoring = number | DmxSpecialChannel;
export type DmxFixture = Omit<ProtocolDmxFixture, 'coloring'> & { coloring: DmxColoring[] };
export type DeviceConfiguration =
	| { output: 'rgb5050'; redGpio: number; greenGpio: number; blueGpio: number; activeLow: boolean }
	| { output: 'dmx'; txGpio: number; fixtures: DmxFixture[] }
	| { output: 'ws281x'; dataGpio: number; mirrorGpio?: number; ledCount: number };

export const DMX_SPECIAL_CHANNELS: readonly DmxSpecialChannel[] = DMX_SPECIAL_CHANNEL_ENTRIES.map(([channel]) => channel);
export const isDmxSpecialChannel = (value: unknown): value is DmxSpecialChannel =>
	typeof value === 'string' && DMX_SPECIAL_CHANNELS.includes(value as DmxSpecialChannel);

export const toEditableLightingConfiguration = (configuration: LightingConfig): DeviceConfiguration[] =>
	configuration.map((output) => {
		if (output.type === 'rgb5050') {
			return { ...output, output: 'rgb5050' };
		}
		if (output.type === 'ws281x') {
			return { ...output, output: 'ws281x' };
		}
		return {
			output: 'dmx',
			txGpio: output.txGpio,
			fixtures: output.fixtures.map((fixture) => ({ ...fixture, coloring: fixture.coloring.map(decodeColoring) }))
		};
	});

export const toLightingConfiguration = (configuration: DeviceConfiguration[]): LightingConfig =>
	configuration.map((output) => {
		if (output.output === 'rgb5050') {
			return {
				type: 'rgb5050',
				redGpio: output.redGpio,
				greenGpio: output.greenGpio,
				blueGpio: output.blueGpio,
				activeLow: output.activeLow
			} satisfies Rgb5050LightingConfig;
		}
		if (output.output === 'ws281x') {
			return {
				type: 'ws281x',
				dataGpio: output.dataGpio,
				mirrorGpio: output.mirrorGpio,
				ledCount: output.ledCount
			} satisfies Ws281xLightingConfig;
		}
		return {
			type: 'dmx',
			txGpio: output.txGpio,
			fixtures: output.fixtures.map((fixture) => ({ ...fixture, coloring: fixture.coloring.map(encodeColoring) }))
		};
	});

export const getInputConfigurationValidationErrors = (
	input: InputConfig,
	lighting: LightingConfig,
	gpio: DeviceInfo['gpio']
): Record<string, string> => ({
	...toErrorMap(getConfigurationValidationErrors(input, lighting), 'input'),
	...gpioErrors(Object.entries(input), gpio)
});
export const getLightingConfigurationValidationErrors = (
	lighting: DeviceConfiguration[],
	input: InputConfig,
	gpio: DeviceInfo['gpio']
): Record<string, string> => ({
	...toErrorMap(getConfigurationValidationErrors(input, toLightingConfiguration(lighting)), 'lighting'),
	...gpioErrors(
		lighting.flatMap((output, index) => {
			const fields =
				output.output === 'dmx'
					? ['txGpio']
					: output.output === 'rgb5050'
						? ['redGpio', 'greenGpio', 'blueGpio']
						: ['dataGpio', 'mirrorGpio'];
			return Object.entries(output)
				.filter(([field]) => fields.includes(field))
				.map(([field, value]) => [`outputs.${index}.${field}`, value] as [string, unknown]);
		}),
		gpio
	)
});

const gpioErrors = (fields: [string, unknown][], gpio: DeviceInfo['gpio']): Record<string, string> => {
	const errors: Record<string, string> = {};
	for (const [field, pin] of fields) {
		if (pin === undefined) {
			continue;
		}
		if (typeof pin !== 'number' || !Number.isInteger(pin) || pin < GPIO_MIN || pin >= gpio.count) {
			errors[field] = `GPIO pin must be between ${GPIO_MIN} and ${gpio.count - 1}.`;
		} else if (gpio.reserved.includes(pin)) {
			errors[field] = `GPIO ${pin} is reserved and cannot be used.`;
		}
	}
	return errors;
};

const toErrorMap = (errors: ReturnType<typeof getConfigurationValidationErrors>, source: 'input' | 'lighting'): Record<string, string> => {
	const result: Record<string, string> = {};
	for (const error of errors) {
		if (error.source === source && !result[error.field]) {
			result[error.field] = error.message;
		}
	}
	return result;
};
const decodeColoring = (value: number): DmxColoring => {
	if (value <= 0xff) {
		return value;
	}
	const channel = DMX_SPECIAL_CHANNEL_ENTRIES.find(([, channelValue]) => channelValue === value);
	if (!channel) {
		throw new Error('Configuration contains an unsupported DMX channel mapping.');
	}
	return channel[0];
};
const encodeColoring = (value: DmxColoring): number => {
	if (typeof value === 'number') {
		return value;
	}
	const channel = DMX_SPECIAL_CHANNEL_ENTRIES.find(([channelName]) => channelName === value);
	if (!channel) {
		throw new Error('Configuration contains an unsupported DMX channel mapping.');
	}
	return channel[1];
};
