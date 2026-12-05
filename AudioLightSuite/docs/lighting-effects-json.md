# Lighting effects JSON configuration

The singular `effect` field has been removed. Configure every lighting output and DMX fixture with `effects`.

Only parameters implemented by each effect are accepted. Unsupported parameters are rejected when loading the configuration.
Colors use `#RRGGBB`, palettes are nonempty lists of colors, and other parameters are finite numbers. Supported parameters are:

| Effects | Parameters |
| --- | --- |
| `spectrum-color`, `band-spectrum` | `palette`, `hueSpeedCyclesPerSecond` |
| `treble-strobe` | `color` |
| `frequency-dominance` | `bandPalette`, `brightnessFloor`, `brightnessCeiling` |
| `musical-tension` | `tensionRiseMs`, `tensionFallMs`, `baseColor`, `accentColor`, `brightnessFloor`, `brightnessCeiling` |
| `beat-step-color-sequencer` | `palette`, `baseBrightness` |
| `rhythm-gate` | `speed`, `tempoFallbackBpm`, `stepsPerBeat`, `color`, `onBrightness`, `offBrightness` |
| `breathing-light`, `breathing-gradient` | `speed`, `color`, `palette`, `periodMs`, `periodSeconds`, `inhaleMs`, `exhaleMs`, `minBrightness`, `maxBrightness` |
| `palette-crossfade` | `speed`, `palette`, `hueSpeedCyclesPerSecond`, `transitionMs`, `brightness` |
| `rotating-rainbow` | `speed`, `palette`, `hueSpeedCyclesPerSecond`, `rainbowCycles`, `brightness` |
| `twinkling-stars` | `speed`, `density`, `starColors`, `palette`, `brightness` |
| `lightning-storm` | `speed`, `eventRate`, `flashBrightness`, `ambientBrightness`, `flashColor`, `ambientColor` |
| `neon-glitch` | `speed`, `eventRate`, `neonPalette`, `palette` |
| `fire-flame-flicker` | `speed`, `firePalette` |
| `double-pulse` | `speed`, `baseColor`, `pulseColor`, `color` |
| `elastic-progress-bar` | `speed`, `color`, `palette`, `brightness`, `minFill`, `maxFill`, `backgroundBrightness` |
| `bass-pulse-center-ripple`, `scanner`, `bouncing-light` | `speed`, `color`, `palette`, `brightness`, `headWidth` |
| `comet-chase` | `speed`, `color`, `palette`, `brightness`, `tailLength` |
| `moving-dark-gaps` | `speed`, `color`, `palette`, `brightness`, `gapSpacing`, `gapWidthPixels`, `gapBrightness` |
| `frequency-color-flow`, `beat-sparks`, `alternating-color-segments`, `aurora-flow` | `speed`, `color`, `palette`, `brightness`, `flowSpeed` |
| `traveling-wave`, `beat-triggered-color-sweep`, `ocean-waves`, `color-wipe`, `particle-collision` | `speed`, `color`, `palette`, `brightness` |

An effect reference is either a short string or an object with an ID and optional parameters:

```json
{ "id": "breathing-light", "parameters": { "color": "#00D9FF" } }
```

`effects` accepts a string or an object for one effect, a flat array for one first-provider-wins stack, or a nested array for
a rotating playlist. The existing effects `spectrum-color`, `treble-strobe`, and `band-spectrum` are valid IDs in every form.

```json
{
  "type": "ws281x",
  "effects": [
    ["spectrum-color", "treble-strobe"],
    [
      {
        "id": "elastic-progress-bar",
        "parameters": {
          "color": "#00D9FF",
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

Spectrum Color accepts an optional `palette` of `#RRGGBB` colors and `hueSpeedCyclesPerSecond`, a fixed rotation rate from
-10 to 10 cycles per second. Zero holds the current color; a negative value reverses the rotation. Each effect reference can
use its own settings. If omitted, the palette is the original red, yellow, green, cyan, blue, and magenta rainbow and its
speed varies with the mid frequencies from 0.02 to 0.11 cycles per second. The Spectrum Color effect preview uses the first
configured occurrence.

```json
{ "id": "spectrum-color", "parameters": { "palette": ["#FF6A00", "#FFD000", "#FF3000"], "hueSpeedCyclesPerSecond": 0.05 } }
```

Band Spectrum accepts the same `palette` and `hueSpeedCyclesPerSecond` parameters. The palette runs from bass to treble;
each band's audio level controls its brightness. The default remains the fixed frequency rainbow, with rotation stopped.
Treble Strobe accepts a single `color` and defaults to white. Its strobe signal remains available with a custom color;
non-white colors do not activate a separate white channel. Each effect preview uses the first configured occurrence.

```json
{ "id": "band-spectrum", "parameters": { "palette": ["#FF4000", "#FFD000", "#00B080"], "hueSpeedCyclesPerSecond": 0.03 } }
```

```json
{ "id": "treble-strobe", "parameters": { "color": "#FF4000" } }
```

All effect IDs are fixture-neutral. WS281x outputs use the strip length reported by the node; other addressable outputs use their configured strip length. RGB5050,
DMX color fixtures, and non-Razer Govee use a 100-pixel virtual strip and average its centered ten pixels to obtain one
uniform RGB color.

Available new IDs are:

- `frequency-dominance`, `musical-tension`, `beat-step-color-sequencer`, `rhythm-gate`, `breathing-light`,
  `palette-crossfade`, `lightning-storm`, `double-pulse`, `neon-glitch`
- `elastic-progress-bar`, `bass-pulse-center-ripple`, `comet-chase`, `frequency-color-flow`, `beat-sparks`,
  `traveling-wave`, `beat-triggered-color-sweep`, `moving-dark-gaps`, `rotating-rainbow`, `bouncing-light`,
  `alternating-color-segments`, `scanner`, `ocean-waves`, `twinkling-stars`, `fire-flame-flicker`,
  `breathing-gradient`, `color-wipe`, `aurora-flow`, `particle-collision`
