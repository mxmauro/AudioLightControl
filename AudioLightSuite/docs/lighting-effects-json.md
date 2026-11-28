# Lighting effects JSON configuration

The singular `effect` field has been removed. Configure every lighting output and DMX fixture with `effects`.

[`data\keys\AudioLightStreamer.conf.schema.json`](..\data\keys\AudioLightStreamer.conf.schema.json) is the authoritative
machine-readable list of IDs, parameter names, value types, ranges, and descriptions. Add its `$schema` reference to custom
configuration files to enable editor completion and validation.

An effect reference is either a short string or an object with an ID and optional parameters:

```json
{ "id": "breathing-light", "parameters": { "color": "#00D9FF" } }
```

`effects` accepts a string or an object for one effect, a flat array for one first-provider-wins stack, or a nested array for
a rotating playlist. The existing effects `spectrum-color`, `treble-strobe`, and `band-spectrum` are valid IDs in every form.

```json
{
  "type": "ws281x",
  "stripLength": 120,
  "effects": [
    ["spectrum-color", "treble-strobe"],
    [
      {
        "id": "elastic-progress-bar",
        "parameters": {
          "color": "#00D9FF",
          "attackMs": 80,
          "releaseMs": 360,
          "backgroundBrightness": 0.03
        }
      },
      "treble-strobe"
    ],
    [{ "id": "breathing-light", "parameters": { "color": "#FF00C8" } }]
  ],
  "rotation": {
    "enabled": true,
    "minDurationMs": 20000,
    "maxDurationMs": 90000
  }
}
```

Within a stack, the first effect that exposes a color output owns that color. Other existing processor effects may still
provide DMX semantic channels such as strobe. The director starts with the first playlist stack, looks for a debounced music
opportunity after the minimum duration, and always changes stack by the maximum duration. Transitions are fixed 350 ms
crossfades.

All effect IDs are fixture-neutral. Addressable outputs render spatial effects at their configured strip length. RGB5050,
DMX color fixtures, and non-Razer Govee use a 100-pixel virtual strip and average its centered ten pixels to obtain one
uniform RGB color.

Available new IDs are:

- `frequency-dominance`, `musical-tension`, `beat-step-color-sequencer`, `rhythm-gate`, `breathing-light`,
  `palette-crossfade`, `lightning-storm`, `double-pulse`, `neon-glitch`
- `elastic-progress-bar`, `bass-pulse-center-ripple`, `comet-chase`, `frequency-color-flow`, `beat-sparks`,
  `traveling-wave`, `beat-triggered-color-sweep`, `moving-dark-gaps`, `rotating-rainbow`, `bouncing-light`,
  `alternating-color-segments`, `scanner`, `ocean-waves`, `twinkling-stars`, `fire-flame-flicker`,
  `breathing-gradient`, `color-wipe`, `aurora-flow`, `particle-collision`
