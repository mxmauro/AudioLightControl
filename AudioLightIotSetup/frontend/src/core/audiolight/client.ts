import { Client } from '@mxmauro/iot-comm.js';
import type { InputBuffer } from './buffer';
import type { InputConfig, LightingConfig, LightingTarget } from './config';
import {
	decodeInputConfig,
	decodeLightingConfig,
	encodeFadeToColor,
	encodeInputConfig,
	encodeLightingConfig,
	encodeRawDmxChannels,
	encodeRawWs281xRgbData,
	encodeSetAndFadeToColor,
	encodeSetColor
} from './config';

export type {
	ConfigurationValidationSource,
	DmxFixture,
	DmxLightingConfig,
	InputConfig,
	LightingConfig,
	LightingTarget,
	Rgb5050LightingConfig,
	Ws281xLightingConfig
} from './config';
export {
	ConfigurationValidationError,
	GPIO_MAX,
	GPIO_MIN,
	getConfigurationValidationErrors,
	LIGHTING_TARGET_ALL,
	WS281X_MAX_LEDS
} from './config';

const CMD_SET_COLOR = 1;
const CMD_FADE_TO_COLOR = 2;
const CMD_SET_AND_FADE_TO_COLOR = 3;
const CMD_SET_RAW_DMX_CHANNEL_DATA = 4;
const CMD_SET_RAW_WS281X_RGB_DATA = 5;
const CMD_SET_MDNS_HOSTNAME = 0x7000;
const CMD_GET_INPUT_CONFIG = 0x7001;
const CMD_SET_INPUT_CONFIG = 0x7002;
const CMD_GET_LIGHTING_CONFIG = 0x7003;
const CMD_SET_LIGHTING_CONFIG = 0x7004;

export class AudioLightClient {
	public constructor(public readonly client: Client) {}
	public async setHostnameCommand(hostname: string): Promise<void> {
		const reply = await this.client.sendCommandAndWaitReply(CMD_SET_MDNS_HOSTNAME, encodeHostname(hostname));
		Client.throwIfCommandError(reply);
	}
	public async getInputConfigCommand(): Promise<InputConfig> {
		const reply = await this.client.sendCommandAndWaitReply(CMD_GET_INPUT_CONFIG, new ArrayBuffer(0));
		return decodeInputConfig(reply);
	}
	public async setInputConfigCommand(config: InputConfig): Promise<void> {
		const reply = await this.client.sendCommandAndWaitReply(CMD_SET_INPUT_CONFIG, encodeInputConfig(config));
		Client.throwIfCommandError(reply);
	}
	public async getLightingConfigCommand(): Promise<LightingConfig> {
		const reply = await this.client.sendCommandAndWaitReply(CMD_GET_LIGHTING_CONFIG, new ArrayBuffer(0));
		return decodeLightingConfig(reply);
	}
	public async setLightingConfigCommand(config: LightingConfig): Promise<void> {
		const reply = await this.client.sendCommandAndWaitReply(CMD_SET_LIGHTING_CONFIG, encodeLightingConfig(config));
		Client.throwIfCommandError(reply);
	}
	public async setColorCommand(target: LightingTarget, red: number, green: number, blue: number): Promise<void> {
		await this.client.sendCommand(CMD_SET_COLOR, encodeSetColor(target, red, green, blue));
	}
	public async fadeToColorCommand(target: LightingTarget, red: number, green: number, blue: number, milliseconds: number): Promise<void> {
		await this.client.sendCommand(CMD_FADE_TO_COLOR, encodeFadeToColor(target, red, green, blue, milliseconds));
	}
	public async setAndFadeToColorCommand(
		target: LightingTarget,
		startRed: number,
		startGreen: number,
		startBlue: number,
		endRed: number,
		endGreen: number,
		endBlue: number,
		milliseconds: number
	): Promise<void> {
		await this.client.sendCommand(
			CMD_SET_AND_FADE_TO_COLOR,
			encodeSetAndFadeToColor(target, startRed, startGreen, startBlue, endRed, endGreen, endBlue, milliseconds)
		);
	}
	public async setRawDmxChannelDataCommand(target: LightingTarget, startChannel: number, data: InputBuffer): Promise<void> {
		await this.client.sendCommand(CMD_SET_RAW_DMX_CHANNEL_DATA, encodeRawDmxChannels(target, startChannel, data));
	}
	public async setRawWs281xRgbDataCommand(target: LightingTarget, firstLed: number, data: InputBuffer): Promise<void> {
		await this.client.sendCommand(CMD_SET_RAW_WS281X_RGB_DATA, encodeRawWs281xRgbData(target, firstLed, data));
	}
}

const encodeHostname = (hostname: string): ArrayBuffer => {
	if (typeof hostname !== 'string' || !/^[A-Za-z0-9-]{1,64}$/.test(hostname)) {
		throw new Error('Invalid hostname');
	}
	return new TextEncoder().encode(`${hostname}\0`).buffer;
};
