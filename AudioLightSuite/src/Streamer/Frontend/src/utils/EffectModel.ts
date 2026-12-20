const percentParameters = new Set([
	'brightnessFloor',
	'brightnessCeiling',
	'baseBrightness',
	'onBrightness',
	'offBrightness',
	'minBrightness',
	'maxBrightness',
	'brightness',
	'density',
	'flashBrightness',
	'ambientBrightness',
	'minFill',
	'maxFill',
	'backgroundBrightness',
	'gapWidth',
	'headWidth',
	'tailLength',
	'gapBrightness'
]);

// -----------------------------------------------------------------------------

export interface Effect {
	id: string;
	parameters?: Record<string, unknown>;
}

export interface EffectPreviewRequest {
	key: string;
	effect: Effect;
}

export interface LightingDraft {
	type: string;
	effects: Effect[] | Effect[][];
	rotation?: { minDurationMs?: number; maxDurationMs?: number; enabled?: boolean; [key: string]: unknown };
	[key: string]: unknown;
}

export interface EffectBuilderSession {
	draft: LightingDraft;
	stacks: Effect[][];
	selected: number;
	selectedEffect: string;
	playlist: boolean;
	clean: string;
	dirty: boolean;
}

export type EffectChannel = 'rgb' | 'rgb-strip' | 'white' | 'uv' | 'dimmer' | 'pan' | 'tilt' | 'strobe';

export interface ParameterDefinition {
	type: 'number' | 'color' | 'palette' | 'direction' | 'boolean' | 'outputs';
	channels?: EffectChannel[];
	default?: unknown;
	automatic?: boolean;
	min?: number;
	max?: number;
	knownDefault?: boolean;
	presenceMatters?: boolean;
	legacySpeedBaseMs?: number;
}

export type EffectMetadata = Record<string, Record<string, ParameterDefinition>>;

export const effectChannels = (effect: Effect, metadata: EffectMetadata): EffectChannel[] => metadata[effect.id]?.$outputs?.channels ?? [];

export const effectIdForName = (name: string): string => {
	const ids: Record<string, string> = {
		SpectrumColor: 'spectrum-color',
		BandSpectrum: 'band-spectrum',
		TrebleStrobe: 'treble-strobe'
	};

	return ids[name] ?? name;
};

type SerializedEffect = Effect | string;
interface SerializedLightingDraft {
	type: string;
	effects: SerializedEffect[] | SerializedEffect[][];
	rotation?: LightingDraft['rotation'];
	[key: string]: unknown;
}

// -----------------------------------------------------------------------------

export const createEmptyDraft = (): LightingDraft => ({ type: 'auto', effects: [] });

export const normalizeStacks = (effects: unknown, metadata: EffectMetadata = {}): Effect[][] => {
	const list = typeof effects === 'string' || (effects && !Array.isArray(effects)) ? [effects] : effects;

	if (!Array.isArray(list) || list.length === 0) {
		return [];
	}
	// Accept both a single flat stack and the nested playlist representation.
	const stacks: unknown[] = Array.isArray(list[0]) ? list : [list];

	return stacks.map((stack) => {
		if (!Array.isArray(stack)) {
			throw new Error('Invalid effect stack');
		}
		return stack.map((effect: unknown) => {
			if (typeof effect === 'string') {
				return { id: effect };
			}
			if (!effect || typeof effect !== 'object' || !('id' in effect) || typeof effect.id !== 'string') {
				throw new Error('Invalid effect');
			}
			const normalized = structuredClone(effect as Effect);
			const parameters = normalized.parameters;
			const timing = Object.entries(metadata[normalized.id] ?? {}).find(
				([, definition]) => typeof definition.legacySpeedBaseMs === 'number' && Number.isFinite(definition.legacySpeedBaseMs)
			);

			if (parameters && timing && typeof parameters.speed === 'number' && parameters.speed > 0) {
				const [name, definition] = timing;

				if (parameters[name] === undefined && definition.legacySpeedBaseMs !== undefined) {
					parameters[name] = Math.min(3600000, Math.max(100, Math.round(definition.legacySpeedBaseMs / parameters.speed) * 100));
				}
				delete parameters.speed;
			}
			return normalized;
		});
	});
};

export const composeDraft = (draft: LightingDraft, stacks: Effect[][], metadata: EffectMetadata = {}): LightingDraft => {
	const result = structuredClone(draft);

	result.effects = stacks.length > 1 ? structuredClone(stacks) : structuredClone(stacks[0] ?? []);

	// Supply valid rotation bounds only when the draft contains multiple stacks.
	if (stacks.length > 1) {
		result.rotation ??= {};
		delete result.rotation.enabled;
		const minimum = result.rotation.minDurationMs;

		if (minimum === undefined || !Number.isInteger(minimum) || minimum < 1 || minimum > 4294967295) {
			result.rotation.minDurationMs = 30000;
		}
		const actualMinimum = result.rotation.minDurationMs ?? 30000;
		const maximum = result.rotation.maxDurationMs;

		if (maximum === undefined || !Number.isInteger(maximum) || maximum < actualMinimum || maximum > 4294967295) {
			result.rotation.maxDurationMs = Math.max(60000, actualMinimum);
		}
	} else if (stacks.length === 1 && result.rotation) {
		delete result.rotation.enabled;
		if (Object.keys(result.rotation).length === 0) {
			delete result.rotation;
		}
	} else {
		delete result.rotation;
	}

	// Remove redundant defaults without changing the editor's in-memory draft.
	const resultStacks = normalizeStacks(result.effects, metadata);

	for (const stack of resultStacks) {
		for (const effect of stack) {
			if (!effect.parameters) {
				continue;
			}
			if (effect.id === 'spectrum-color' || effect.id === 'band-spectrum') {
				delete effect.parameters.hueSpeedCyclesPerSecond;
			}
			for (const [name, value] of Object.entries(effect.parameters)) {
				const definition = metadata[effect.id]?.[name];

				if (definition?.type === 'boolean' && typeof definition.default === 'boolean' && value === definition.default) {
					delete effect.parameters[name];
					continue;
				}
				if (definition?.type === 'direction' && value === definition.default) {
					// Spectrum color uses direction presence to select its rendering mode.
					if (effect.id !== 'spectrum-color') {
						delete effect.parameters[name];
					}
					continue;
				}
				if (
					definition?.type === 'color' &&
					definition.knownDefault &&
					!definition.presenceMatters &&
					typeof value === 'string' &&
					typeof definition.default === 'string' &&
					value.toLowerCase() === definition.default.toLowerCase()
				) {
					delete effect.parameters[name];
					continue;
				}
				if (definition?.type !== 'number' || definition.automatic || value !== definition.default) {
					continue;
				}
				if (name === 'hueCycleMs' && effect.id === 'spectrum-color' && effect.parameters.direction === undefined) {
					continue;
				}
				if (
					name === 'maxBrightness' &&
					typeof effect.parameters.minBrightness === 'number' &&
					typeof value === 'number' &&
					effect.parameters.minBrightness > value
				) {
					continue;
				}
				delete effect.parameters[name];
			}
			if (Object.keys(effect.parameters).length === 0) {
				delete effect.parameters;
			}
		}
	}
	result.effects = stacks.length > 1 ? resultStacks : (resultStacks[0] ?? []);
	return result;
};

export const humanize = (name: string): string => {
	const words = name
		.replace(/[-_]+/g, ' ')
		.replace(/([a-z0-9])([A-Z])/g, '$1 $2')
		.replace(/([A-Z]+)([A-Z][a-z])/g, '$1 $2')
		.toLowerCase()
		.replace(/\bbpm\b/g, 'BPM');

	return words.charAt(0).toUpperCase() + words.slice(1);
};

export const numericPresentation = (name: string): { scale: number; unit: string } => {
	if (percentParameters.has(name) || name === 'speed') {
		return { scale: 1, unit: '%' };
	}
	if (name === 'eventsPerMinute') {
		return { scale: 1, unit: 'events/min' };
	}
	if (name.endsWith('Seconds')) {
		return { scale: 1000, unit: 'ms' };
	}
	if (name.endsWith('Ms')) {
		return { scale: 1, unit: 'ms' };
	}
	if (name === 'tempoFallbackBpm') {
		return { scale: 1, unit: 'BPM' };
	}
	if (name === 'stepsPerBeat') {
		return { scale: 1, unit: 'steps/beat' };
	}
	if (name === 'rainbowCycles') {
		return { scale: 1, unit: 'repetitions' };
	}
	if (name === 'movementCyclesPerMinute') {
		return { scale: 1, unit: 'cycles/min' };
	}
	return { scale: 1, unit: '' };
};

export const displayedDefault = (name: string, definition: ParameterDefinition, parameters: Record<string, unknown>): number | null => {
	if (!definition.automatic) {
		if (name === 'maxBrightness' && typeof definition.default === 'number' && typeof parameters.minBrightness === 'number') {
			return Math.max(definition.default, parameters.minBrightness);
		}
		return typeof definition.default === 'number' ? definition.default : null;
	}
	if (name === 'transitionMs') {
		const cycle = parameters.colorCycleSeconds;
		const durationSeconds = Math.min(600, Math.max(0.1, typeof cycle === 'number' ? cycle : 1 / 0.12));
		const count = Array.isArray(parameters.palette) && parameters.palette.length ? parameters.palette.length : 4;
		const duration = (650 * durationSeconds) / count;

		return duration <= (definition.max ?? 60000) ? duration : null;
	}
	return null;
};

const prepareLightingJson = (value: LightingDraft): SerializedLightingDraft => {
	const result = structuredClone(value);
	const stacks = Array.isArray(result.effects[0]) ? (result.effects as Effect[][]) : [result.effects as Effect[]];

	// Limit serialized parameter precision without modifying the source draft.
	for (const stack of stacks) {
		for (const effect of stack) {
			if (!effect || typeof effect !== 'object') {
				continue;
			}
			const parameters = effect.parameters;

			if (!parameters) {
				continue;
			}
			for (const [name, parameter] of Object.entries(parameters)) {
				if (typeof parameter === 'number' && Number.isFinite(parameter)) {
					parameters[name] = Number(parameter.toFixed(3));
				}
			}
		}
	}
	// Keep unknown effect fields intact; only an otherwise empty effect can use the shorthand.
	const compact = (effect: Effect): SerializedEffect => {
		if (effect && typeof effect === 'object' && typeof effect.id === 'string') {
			const keys = Object.keys(effect);

			if (keys.every((key) => key === 'id' || (key === 'parameters' && effect.parameters && !Object.keys(effect.parameters).length))) {
				return effect.id;
			}
		}
		return effect;
	};
	return { ...result, effects: Array.isArray(result.effects[0]) ? stacks.map((stack) => stack.map(compact)) : stacks[0].map(compact) };
};

export const formatLightingJson = (value: LightingDraft): string => JSON.stringify(prepareLightingJson(value), null, 2);

export const formatEffectsPreview = (value: LightingDraft): string => {
	const draft = prepareLightingJson(value);
	const fields = { effects: draft.effects, ...(draft.rotation ? { rotation: draft.rotation } : {}) };

	return JSON.stringify(fields, null, 2).slice(2, -2).replace(/^ {2}/gm, '');
};
