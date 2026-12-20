# Lighting effects JSON configuration

The singular `effect` field has been removed. Configure every lighting output and DMX fixture with `effects`.

Only parameters implemented by each effect are accepted. Unsupported parameters are rejected when loading the configuration.
Colors use `#RRGGBB`, palettes are nonempty lists of colors, and `direction` uses the choices supported by each effect. `solid` and
`mirror` are booleans; other parameters are finite numbers.
Supported parameters are:

The builder hides redundant legacy parameters for Beat Sparks, Rhythm Gate, Twinkling Stars, Neon Glitch, and Double Pulse.
Existing configurations may still contain them. Rhythm Gate uses the detected beat and remains dark until tempo and beat phase are ready;
its legacy `speed` and `tempoFallbackBpm` values no longer affect its output.

| Effects | Parameters |
| --- | --- |
| `spectrum-color`, `band-spectrum` | `palette`, `hueCycleMs`, `direction` |
| `treble-strobe` | `color` |
| `frequency-dominance` | `bandPalette`, `brightnessFloor`, `brightnessCeiling` |
| `musical-tension` | `tensionRiseMs`, `tensionFallMs`, `baseColor`, `accentColor`, `brightnessFloor`, `brightnessCeiling` |
| `beat-step-color-sequencer` | `palette`, `baseBrightness` |
| `rhythm-gate` | `speed`, `tempoFallbackBpm`, `stepsPerBeat`, `color`, `onBrightness`, `offBrightness` |
| `breathing-light` | `color`, `palette`, `brightenTimeSeconds`, `dimTimeSeconds`, `minBrightness`, `maxBrightness` |
| `breathing-gradient` | `color`, `palette`, `brightenTimeSeconds`, `dimTimeSeconds`, `minBrightness`, `maxBrightness`, `mirror` |
| `palette-crossfade` | `palette`, `colorCycleSeconds`, `transitionMs`, `brightness` |
| `band-crossfade` | `palette`, `colorCycleSeconds`, `transitionMs`, `brightness`, `direction`, `solid` |
| `rotating-rainbow` | `palette`, `colorCycleSeconds`, `rainbowCycles`, `brightness`, `mirror` |
| `twinkling-stars` | `twinkleIntervalMs`, `density`, `starColors`, `palette`, `brightness`, `mirror` |
| `lightning-storm` | `eventsPerMinute`, `flashBrightness`, `ambientBrightness`, `flashColor`, `ambientColor` |
| `neon-glitch` | `eventsPerMinute`, `neonPalette`, `palette` |
| `fire-flame-flicker` | `flickerIntervalMs`, `firePalette` |
| `double-pulse` | `cycleMs`, `baseColor`, `pulseColor`, `color` |
| `elastic-progress-bar` | `paletteCycleMs`, `color`, `palette`, `brightness`, `minFill`, `maxFill`, `backgroundBrightness`, `mirror` |
| `bass-pulse-center-ripple`, `scanner`, `bouncing-light` | `cycleMs`, `color`, `palette`, `brightness`, `headWidth`, `mirror` |
| `comet-chase` | `cycleMs`, `color`, `palette`, `brightness`, `tailLength`, `mirror` |
| `moving-dark-gaps` | `cycleMs`, `color`, `palette`, `brightness`, `gapSpacing`, `gapWidth`, `gapBrightness`, `mirror` |
| `frequency-color-flow` | `paletteCycleMs`, `color`, `palette`, `brightness`, `mirror` |
| `beat-sparks` | `cycleMs`, `color`, `palette`, `brightness`, `movementCyclesPerMinute`, `mirror` |
| `alternating-color-segments` | `color`, `palette`, `brightness`, `movementCyclesPerMinute`, `direction` |
| `ocean-waves` | `cycleMs`, `color`, `palette`, `brightness`, `mirror`, `waveCount` (1 or 2; default 2) |
| `color-wipe`, `particle-collision` | `cycleMs`, `color`, `palette`, `brightness`, `mirror` |
| `beat-triggered-color-sweep` | `paletteCycleMs`, `color`, `palette`, `brightness`, `mirror` |

Brightness, fill, density, head width, tail length and gap width use percentages: `30` means 30%. Head width is the full width
between the points at which the head falls to approximately 37% of its peak; tail length is the distance to that level.
Gap width is the fraction of each repeating gap. Breathing times
and color cycle duration are in seconds; movement is in cycles per minute, and rainbow cycles is a repetition count.
Lightning and glitch events use an average number of events per minute. Their random timing differs from older probability-based
versions. Alternating segments and aurora now move their colors along the strip, so their appearance also differs from older versions.
Other existing configurations must be migrated manually to these units and parameter names.

Animation `cycleMs` and `paletteCycleMs` values are full cycles in milliseconds; zero freezes the time-driven animation while audio
responses remain active. For audio-modulated or multi-wave effects, a cycle is a reference duration and the visible motion can vary.
`twinkleIntervalMs` and `flickerIntervalMs` are approximate average intervals; zero freezes their time-driven changes. These timing
values accept 0 or multiples of 100 up to 3600000 ms. The builder converts legacy `speed` percentages to the nearest 100 ms; existing
configurations with `speed` remain supported, and an explicit new timing parameter takes precedence if both are present.

Default timing values (ms) are:

| Effect | Default | Meaning |
| --- | ---: | --- |
| Scanner | 3300 | One pass, including the reset to the start |
| Bouncing Light | 7400 | One out-and-back trip |
| Moving Dark Gaps | 3100 | One pattern repetition |
| Double Pulse | 1200 | One two-pulse sequence |
| Elastic Progress Bar | 25000 | Palette round trip |
| Frequency Color Flow, Beat Triggered Color Sweep | 12500 | Palette cycle |
| Color Wipe | 10000 | Base wipe cycle |
| Comet Chase | 8300 | Base trip around the strip |
| Bass Pulse Center Ripple | 7900 | Base oscillation |
| Traveling Wave | 5200 | Base wave cycle |
| Beat Sparks | 2000 | Underlying wave cycle |
| Ocean Waves | 14000 | Reference cycle of the slower wave |
| Particle Collision | 25100 | Reference cycle of the collision center |
| Twinkling Stars | 1300 | Approximate twinkle interval per star |
| Fire Flame Flicker | 200 | Approximate interval between flicker changes |

For spatial effects with a direction, `forward` moves toward the right of the displayed strip and `reverse` moves left. Band Spectrum
and Band Crossfade now use this orientation; existing configurations that need their previous movement can swap their direction.
For spatial effects without direction, `mirror` is an optional boolean (default false) that reverses the rendered RGB array.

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
          "backgroundBrightness": 3
        }
      },
      "treble-strobe"
    ],
    [{ "id": "breathing-light", "parameters": { "color": "#FF00C8" } }]
  ],
  "rotation": {
    "minDurationMs": 20000,
    "maxDurationMs": 90000
  }
}
```

Within a stack, the first effect that exposes a color output owns that color. Other existing processor effects may still
provide DMX semantic channels such as strobe. The director starts with the first playlist stack, looks for a debounced music
opportunity after the minimum duration, and always changes stack by the maximum duration. Transitions are fixed 350 ms
crossfades. A playlist with multiple stacks rotates automatically; `rotation` supplies the duration limits. The legacy
`rotation.enabled` property is ignored.

Spectrum Color accepts an optional `palette`, `hueCycleMs` (100–600000 ms, default 1000), and `direction`. Direction can be
`automatic`, `forward`, `reverse`, or `stopped`. With neither duration nor direction specified, automatic mode varies speed with
the mid frequencies. A duration without a direction selects forward rotation. The default palette is the original rainbow.
The legacy `hueSpeedCyclesPerSecond` field is accepted but ignored.

```json
{ "id": "spectrum-color", "parameters": { "palette": ["#FF6A00", "#FFD000", "#FF3000"], "hueCycleMs": 20000, "direction": "forward" } }
```

Band Spectrum accepts the same duration and palette; its direction can be `forward`, `reverse`, or `stopped`. It defaults to
forward rotation with a 1000 ms cycle. The palette runs from bass to treble; each band's audio level controls its brightness.
Treble Strobe accepts a single `color` and defaults to white. Its strobe signal remains available with a custom color;
non-white colors do not activate a separate white channel. Each effect preview uses the first configured occurrence.

```json
{ "id": "band-spectrum", "parameters": { "palette": ["#FF4000", "#FFD000", "#00B080"], "hueCycleMs": 33333.333, "direction": "forward" } }
```

Palette Crossfade and Band Crossfade hold each color arrangement for `colorCycleSeconds` (default 1 second), then transition over
`transitionMs` (default 200 ms). The transition accepts 0 for an immediate change, or multiples of 100 ms up to 60000 ms. Existing
`colorCycleSeconds` values now specify the hold per arrangement rather than the duration of the complete palette loop.

Band Crossfade distributes a palette across the strip using the same band positions as Band Spectrum, without audio-controlled brightness.
It crossfades all positions together by one palette color and continues during silence. `direction` defaults to `forward` and can also be
`reverse`. The boolean `solid` defaults to false for smooth gradients; true displays distinct color bars that still crossfade over time.

```json
{ "id": "band-crossfade", "parameters": { "palette": ["#FF4000", "#FFD000", "#00B080"], "colorCycleSeconds": 12, "direction": "reverse" } }
```

```json
{ "id": "treble-strobe", "parameters": { "color": "#FF4000" } }
```

All effect IDs are fixture-neutral. WS281x outputs use the strip length reported by the node; other addressable outputs use their configured strip length. RGB5050,
DMX color fixtures, and non-Razer Govee use a 100-pixel virtual strip and average its centered ten pixels to obtain one
uniform RGB color.

Available new IDs are:

- `frequency-dominance`, `musical-tension`, `beat-step-color-sequencer`, `rhythm-gate`, `breathing-light`,
  `palette-crossfade`, `band-crossfade`, `lightning-storm`, `double-pulse`, `neon-glitch`
- `elastic-progress-bar`, `bass-pulse-center-ripple`, `comet-chase`, `frequency-color-flow`, `beat-sparks`,
  `beat-triggered-color-sweep`, `moving-dark-gaps`, `rotating-rainbow`, `bouncing-light`,
  `alternating-color-segments`, `scanner`, `ocean-waves`, `twinkling-stars`, `fire-flame-flicker`,
  `breathing-gradient`, `color-wipe`, `particle-collision`
