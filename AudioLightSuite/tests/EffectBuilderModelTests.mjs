import assert from 'node:assert/strict';
import {
    composeDraft,
    createEmptyDraft,
    displayedDefault,
    effectChannels,
    effectIdForName,
    formatEffectsPreview,
    formatLightingJson,
    humanize,
    normalizeStacks,
    numericPresentation
} from '../src/Streamer/Frontend/src/utils/EffectModel.ts';

// -----------------------------------------------------------------------------

const outputMetadata = { 'treble-strobe': { $outputs: { type: 'outputs', channels: ['rgb', 'white', 'strobe'] } } };
assert.deepEqual(effectChannels({ id: 'treble-strobe' }, outputMetadata), ['rgb', 'white', 'strobe']);
assert.deepEqual(effectChannels({ id: 'treble-strobe', parameters: { color: '#FFffff' } }, outputMetadata), ['rgb', 'white', 'strobe']);
assert.deepEqual(effectChannels({ id: 'treble-strobe', parameters: { color: '#ff0000' } }, outputMetadata), ['rgb', 'white', 'strobe']);
assert.deepEqual(effectChannels({ id: 'treble-strobe' }, outputMetadata), ['rgb', 'white', 'strobe']);
assert.deepEqual(effectChannels({ id: 'unknown' }, outputMetadata), []);
assert.equal(effectIdForName('TrebleStrobe'), 'treble-strobe');
assert.equal(effectIdForName('BandSpectrum'), 'band-spectrum');
assert.equal(effectIdForName('scanner'), 'scanner');

assert.deepEqual(createEmptyDraft(), { type: 'auto', effects: [] });
assert.deepEqual(normalizeStacks(['band-spectrum', { id: 'scanner' }]), [[{ id: 'band-spectrum' }, { id: 'scanner' }]]);
const animationMetadata = { scanner: { cycleMs: { type: 'number', default: 3300, legacySpeedBaseMs: 3267.9739 } } };
assert.deepEqual(normalizeStacks([{ id: 'scanner', parameters: { speed: 140 } }], animationMetadata), [
    [{ id: 'scanner', parameters: { cycleMs: 2300 } }]
]);
assert.deepEqual(normalizeStacks([{ id: 'scanner', parameters: { speed: 140, cycleMs: 0 } }], animationMetadata), [
    [{ id: 'scanner', parameters: { cycleMs: 0 } }]
]);
assert.deepEqual(normalizeStacks([{ id: 'scanner', parameters: { speed: 140 } }]), [
    [{ id: 'scanner', parameters: { speed: 140 } }]
]);
assert.throws(() => normalizeStacks([[null]]));
const draft = {
    type: 'auto',
    effects: [],
    rotation: { enabled: false, custom: 3 }
};
const stacks = [[{ id: 'scanner' }], [{ id: 'band-spectrum' }]];
// Composition should normalize rotation without mutating the editable inputs.
const result = composeDraft(draft, stacks);
assert.deepEqual(result.rotation, {
    minDurationMs: 30000,
    maxDurationMs: 60000,
    custom: 3
});
assert.equal(draft.rotation.enabled, false);
stacks[0][0].id = 'changed';
assert.equal(result.effects[0][0].id, 'scanner');
const metadata = {
    scanner: {
        speed: { type: 'number', default: 1 },
        maxBrightness: { type: 'number', default: 0.9 }
    }
};
const withDefaults = composeDraft(
    createEmptyDraft(),
    [
        [
            {
                id: 'scanner',
                parameters: { speed: 1, minBrightness: 0.95, maxBrightness: 0.9 }
            }
        ]
    ],
    metadata
);
assert.deepEqual(withDefaults.effects[0].parameters, {
    minBrightness: 0.95,
    maxBrightness: 0.9
});
assert.equal(humanize('alternating-color-segments'), 'Alternating color segments');
assert.equal(humanize('tempoFallbackBpm'), 'Tempo fallback BPM');
assert.deepEqual(numericPresentation('brightness'), { scale: 1, unit: '%' });
assert.deepEqual(numericPresentation('brightenTimeSeconds'), { scale: 1000, unit: 'ms' });
assert.deepEqual(numericPresentation('colorCycleSeconds'), { scale: 1000, unit: 'ms' });
assert.deepEqual(numericPresentation('hueCycleMs'), { scale: 1, unit: 'ms' });
assert.deepEqual(numericPresentation('movementCyclesPerMinute'), {
    scale: 1,
    unit: 'cycles/min'
});
assert.equal(displayedDefault('transitionMs', { type: 'number', automatic: true }, { colorCycleSeconds: 2 }), 325);
assert.match(
    formatLightingJson({
        type: 'auto',
        effects: [{ id: 'scanner', parameters: { brightness: 30, headWidth: 0.29999999999999, speed: 12.34567 } }]
    }),
    /"brightness": 30,\s+"headWidth": 0\.3,\s+"speed": 12\.346/
);
const roundTrip = {
    type: 'auto',
    effects: [{ id: 'scanner', parameters: { brightness: 30.00000000001, headWidth: 8.33349 } }],
    custom: 0.123456
};
const serialized = formatLightingJson(roundTrip);
assert.deepEqual(JSON.parse(serialized), {
    type: 'auto',
    effects: [{ id: 'scanner', parameters: { brightness: 30, headWidth: 8.333 } }],
    custom: 0.123456
});
assert.equal(roundTrip.effects[0].parameters.headWidth, 8.33349);
assert.equal(
    formatEffectsPreview(roundTrip),
    '"effects": [\n  {\n    "id": "scanner",\n    "parameters": {\n      "brightness": 30,\n      "headWidth": 8.333\n    }\n  }\n]'
);
assert.equal(formatEffectsPreview(createEmptyDraft()), '"effects": []');
assert.deepEqual(JSON.parse(`{${formatEffectsPreview(result)}}`), { effects: [['scanner'], ['band-spectrum']], rotation: result.rotation });
assert.match(formatEffectsPreview(result), /\],\n"rotation": \{/);
assert.equal(roundTrip.effects[0].parameters.headWidth, 8.33349);
const spectrumMetadata = { 'spectrum-color': { hueCycleMs: { type: 'number', default: 1000 } } };
const fixedSpectrum = composeDraft(createEmptyDraft(), [[{ id: 'spectrum-color', parameters: { hueCycleMs: 1000 } }]], spectrumMetadata);
assert.equal(fixedSpectrum.effects[0].parameters.hueCycleMs, 1000);
const legacySpectrum = composeDraft(
    createEmptyDraft(),
    [[{ id: 'spectrum-color', parameters: { hueSpeedCyclesPerSecond: -1 } }]],
    spectrumMetadata
);
assert.equal(legacySpectrum.effects[0].parameters, undefined);
const directionMetadata = {
    scanner: {
        direction: { type: 'direction', default: 'forward' },
        color: { type: 'color', default: '#ff0000', knownDefault: true },
        accent: { type: 'color', default: '#ffffff', knownDefault: true, presenceMatters: true }
    },
    'spectrum-color': { direction: { type: 'direction', default: 'automatic' } }
};
const directionDraft = composeDraft(createEmptyDraft(), [[
    { id: 'scanner', parameters: { direction: 'forward', color: '#FF0000' } },
    { id: 'scanner', parameters: { direction: 'reverse' } },
    { id: 'scanner', parameters: { accent: '#ffffff' } },
    { id: 'spectrum-color', parameters: { direction: 'automatic', hueCycleMs: 1000 } },
    { id: 'scanner', custom: true }
]], directionMetadata);
assert.deepEqual(JSON.parse(formatLightingJson(directionDraft)).effects, [
    'scanner',
    { id: 'scanner', parameters: { direction: 'reverse' } },
    { id: 'scanner', parameters: { accent: '#ffffff' } },
    { id: 'spectrum-color', parameters: { direction: 'automatic', hueCycleMs: 1000 } },
    { id: 'scanner', custom: true }
]);
assert.deepEqual(JSON.parse(`{${formatEffectsPreview(directionDraft)}}`).effects, JSON.parse(formatLightingJson(directionDraft)).effects);
assert.deepEqual(JSON.parse(formatLightingJson({ type: 'auto', effects: [{ id: 'scanner', parameters: {} }] })).effects, ['scanner']);
assert.deepEqual(directionDraft.effects[0], { id: 'scanner' });
const solidMetadata = { 'band-crossfade': { solid: { type: 'boolean', default: false } } };
const solidDraft = composeDraft(createEmptyDraft(), [[
    { id: 'band-crossfade', parameters: { solid: false } },
    { id: 'band-crossfade', parameters: { solid: true } }
]], solidMetadata);
assert.deepEqual(JSON.parse(formatLightingJson(solidDraft)).effects, [
    'band-crossfade',
    { id: 'band-crossfade', parameters: { solid: true } }
]);
console.log('Effect builder model tests passed');
