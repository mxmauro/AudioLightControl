# WS2815 Single-Strip RGB Effects — Implementation Specification

## Goal and scope

Implement **19 visual effects** that generate RGB values for a **single one-dimensional addressable LED strip**. Seven are music-reactive and twelve are autonomous. The rendering code must not require a matrix, stacked strips, physical layout, or LED-specific transport. The caller owns communication with the WS2815 device.

Each effect renders an array of `N` RGB pixels (`0..255` per channel) for an arbitrary `N >= 1`. Use time-based animation so speed is independent of rendering frame rate. Prefer smooth, configurable animations with consistent behavior for 30, 60, or more updates per second. No audio synthesis, FFT, onset detection, or device protocol is required here: music-reactive effects consume already-extracted audio features.

## Suggested renderer contract (language-agnostic)

- `render(effectId, elapsedSeconds, deltaSeconds, pixelCount, parameters, audioFeatures, state) -> RGB[pixelCount]`.
- `elapsedSeconds` is monotonic animation time; `deltaSeconds` is elapsed time since the previous render. Maintain per-instance state across frames (e.g. particles, current brightness, beat events, selected colors).
- `audioFeatures` includes normalized `bass`, `mids`, `treble` in `[0,1]`; onset events `kick`, `snare`, `hat` (booleans or event counters); optionally `beatPhase` `[0,1)`, `bpm`, and overall `energy`. Never assume beatPhase or BPM is available.
- Parameters should have documented defaults and safe ranges; allow effect colors, palette, brightness, direction, speed, size, softness, attack/release, and density where meaningful.
- Effects should be independently instantiable, resettable, deterministic with an optional random seed, and testable without hardware.
- Use continuous/subpixel coordinates for smooth motion. For tiny strips, gracefully clamp sizes, positions, and number of entities.
- Work in float or fixed-point linear light internally where practical; clamp and quantize to 8-bit RGB only at output. Gamma correction, global brightness limiting, and power limiting belong in an optional shared post-processing stage rather than being baked into each effect.
- Prefer a defined blend mode (additive, alpha, max, or replacement) for optional future layering, but the first implementation can render one effect at a time.

### Timing and event handling

- Example test rhythm: **128 BPM**, quarter-note kicks about every **468.75 ms**, eighth-note hats about every **234.4 ms**. These are examples, not hardcoded timings.
- Onsets should create events once, not retrigger continuously while an input boolean remains true. If the upstream interface emits one-frame pulses, consume those pulses; if it emits persistent flags, detect rising edges.
- Apply configurable attack/release smoothing to continuous audio features. Use time constants rather than fixed per-frame interpolation amounts: `alpha = 1 - exp(-dt/tau)`.
- If no audio data is available, music-reactive effects should remain stable or fade to an idle look rather than producing random false beats.

## Music-reactive effects (M01–M07)

### M01 — Elastic Progress Bar

**Look:** A colored bar fills from one end (or optionally outward from the center) according to bass energy. The leading edge moves fluidly, not in abrupt LED-sized jumps.

**Behavior:** Map smoothed bass `[0,1]` to target fill length `[0,N]`. Use fast attack and slower release, or configurable spring-like easing. The leading edge may be antialiased across adjacent LEDs. Optional kick onset adds a brief overshoot or brightness accent. Lit pixels use a solid color or gradient; unfilled pixels are off or dim background.

**Parameters:** `fillOrigin`, `palette`, `minFill`, `maxFill`, `attackMs`, `releaseMs`, `edgeSoftness`, `kickBoost`, `backgroundBrightness`.

### M02 — Bass Pulse / Center Ripple

**Look:** A bright pulse appears near the strip center on a kick and travels toward both ends, fading as it expands.

**Behavior:** Each kick creates an independent ripple with an age, center, propagation speed, width, and decaying intensity. Two symmetric wavefronts move toward the ends. Allow overlapping ripples; optionally add a brief center flash. No need for a second physical strip.

**Parameters:** `pulseColor`, `speedPixelsPerSecond`, `widthPixels`, `lifetimeMs`, `decayCurve`, `maxConcurrentRipples`, `centerFlash`, `backgroundColor`.

### M03 — Comet Chase

**Look:** One or more bright moving heads with fading tails travel along the strip.

**Behavior:** Kick, snare, or hat onsets can spawn comets of different sizes/colors/speeds. Comets move independently of subsequent audio events, with a decaying tail. Support one-way travel, wraparound, and optional bounce. Cap the number of concurrent comets and fade gracefully.

**Parameters:** `triggerMapping`, `headColor`, `speed`, `tailLength`, `tailDecay`, `directionMode`, `maxComets`, `spawnPosition`.

### M04 — Frequency Color Flow

**Look:** A rainbow or configurable gradient spans the strip. Different regions brighten or dim according to the energy of corresponding audio bands.

**Behavior:** Map positions along the strip to frequency-band weights (bass on one side, mids in the center, treble on the other, or configurable positions). Interpolate the weights smoothly to avoid hard region boundaries. Modulate local brightness using smoothed band energy. Optionally drift the hue gradient slowly over time.

**Parameters:** `palette`, `bandPositions`, `bandWidths`, `baselineBrightness`, `energyGain`, `attackMs`, `releaseMs`, `hueDriftSpeed`.

### M05 — Beat Sparks

**Look:** Brief, localized white or colored flashes appear over a dim strip or gradient.

**Behavior:** Hi-hat/cymbal onsets spawn small short-lived spark particles; optional snare onsets create larger accents. Spawn positions can be seeded random. Each spark has a fast attack and short decay. Avoid full-strip strobing by default. Cap density and peak brightness.

**Parameters:** `sparkColors`, `sparkWidth`, `sparkLifetimeMs`, `hatSpawnCount`, `snareSpawnCount`, `densityCap`, `backgroundPalette`, `flashIntensity`.

### M06 — Traveling Wave

**Look:** Soft bands of brightness move along the strip as waves, without requiring physical vertical displacement.

**Behavior:** Compute one or more spatial sine or Gaussian wave patterns. Animate their phase over time. Bass controls amplitude or wave width; mids can introduce a second wave; treble can add fine texture. Smooth audio modulation to prevent harsh flicker.

**Parameters:** `palette`, `waveCount`, `wavelengthPixels`, `speed`, `bassAmplitude`, `midsAmplitude`, `trebleTexture`, `minBrightness`, `maxBrightness`.

### M07 — Beat-Triggered Color Sweep

**Look:** On a strong beat, a new color enters at one end and progressively replaces the previous color.

**Behavior:** Kick or strong-onset event triggers a sweep with a configurable duration and easing. Choose next color from palette, cycling or seeded random. A new beat during an active sweep can queue, replace, or overlap the sweep (configurable). Keep the already-swept pixels at the new color until the next transition.

**Parameters:** `palette`, `trigger`, `sweepDurationMs`, `direction`, `easing`, `retriggerPolicy`, `edgeSoftness`.

## Autonomous effects (A01–A12)

These must operate correctly without any audio input.

### A01 — Moving Dark Gaps

**Look:** A fully lit solid-colored or gradient strip contains **one, two, or three dark/off gaps** moving from one end to the other.

**Behavior:** Each gap covers a configurable number of consecutive LEDs. Gaps travel smoothly at a fixed speed, wrapping at the ends or bouncing. Multiple gaps can be evenly spaced or independently positioned. Soft-edge mode dims nearby pixels instead of creating only hard black boundaries. The background remains fully illuminated except at gap positions.

**Parameters:** `backgroundColorOrPalette`, `gapCount` (default 1, supported 1–3), `gapWidthPixels`, `gapSpacing`, `speedPixelsPerSecond`, `direction`, `wrapOrBounce`, `edgeSoftness`, `gapBrightness` (default 0).

### A02 — Rotating Rainbow

**Look:** A rainbow gradient continuously slides along the strip.

**Behavior:** Map pixel coordinate and time to hue with configurable spatial repeat count. Maintain seamless wraparound; brightness and saturation remain configurable.

**Parameters:** `rainbowCycles`, `hueSpeedCyclesPerSecond`, `direction`, `saturation`, `brightness`.

### A03 — Bouncing Light

**Look:** A single small bright dot moves back and forth between the strip ends, optionally leaving a short fading trail.

**Behavior:** Position follows a triangle wave or reflected motion. Keep speed constant through travel; reverse at boundaries. Optional tail follows the direction of motion.

**Parameters:** `dotColor`, `dotWidth`, `speedPixelsPerSecond`, `tailLength`, `tailDecay`, `backgroundColor`.

### A04 — Alternating Color Segments

**Look:** Repeating blocks of two or more colors move along the strip.

**Behavior:** Construct a repeating sequence of colored segments with configurable lengths, then scroll the pattern continuously with seamless wrapping. Optionally use a static pattern with periodic palette rotation.

**Parameters:** `colors`, `segmentWidths`, `scrollSpeed`, `direction`, `transitionSoftness`, `brightness`.

### A05 — Scanner / Cylon

**Look:** A wider, soft-edged bright segment sweeps back and forth with a long fading tail.

**Behavior:** Use reflected position at boundaries. The head is wider and softer than A03, and the fading trail is a prominent part of the effect. Optionally maintain trail persistence in a buffer, decayed by elapsed time.

**Parameters:** `headColor`, `headWidth`, `speed`, `trailLength`, `trailHalfLifeMs`, `backgroundColor`, `edgeSoftness`.

### A06 — Ocean Waves

**Look:** Slow overlapping cyan/blue brightness waves create a water-like flowing effect.

**Behavior:** Combine 2–3 waves with different wavelengths, speeds, and phases; optionally add slowly changing noise. Map the result through a blue/cyan palette, avoiding abrupt jumps.

**Parameters:** `palette`, `waveSpeeds`, `wavelengths`, `amplitudes`, `noiseAmount`, `brightnessRange`.

### A07 — Twinkling Stars

**Look:** Individual LEDs brighten and fade at pseudo-random positions and times.

**Behavior:** Spawn sparkles at a configurable average rate. Each sparkle has a lifetime and smooth envelope, potentially overlapping. Use a seeded PRNG for reproducible tests. Avoid excessively frequent full-strip flashes.

**Parameters:** `starColors`, `starsPerSecond`, `lifetimeRangeMs`, `peakBrightnessRange`, `maxActiveStars`, `backgroundColor`.

### A08 — Fire / Flame Flicker

**Look:** Irregular warm red/orange/yellow flicker suggests candlelight or fire.

**Behavior:** Generate spatially correlated, temporally smooth brightness/noise, not independent white noise every frame. Map intensity to a warm palette. Provide gentle candle and energetic fire presets. No matrix-based flame simulation is needed.

**Parameters:** `firePalette`, `flickerSpeed`, `spatialScale`, `turbulence`, `minBrightness`, `maxBrightness`, `preset`.

### A09 — Breathing Gradient

**Look:** A static or slowly drifting gradient smoothly brightens and dims together.

**Behavior:** Apply a periodic smooth envelope (e.g. sinusoidal or eased inhale/hold/exhale) to a color or gradient. Ensure no hard jump at the cycle boundary.

**Parameters:** `palette`, `periodSeconds`, `inhaleRatio`, `holdRatio`, `minBrightness`, `maxBrightness`, `gradientDriftSpeed`.

### A10 — Color Wipe

**Look:** One color fills the strip progressively from an end, then another color replaces it.

**Behavior:** Sweep a boundary across the strip over a configured duration. When complete, hold for an optional interval and select the next color. Unlike M07, this is timer-driven and requires no onset.

**Parameters:** `palette`, `wipeDurationSeconds`, `holdSeconds`, `directionMode`, `edgeSoftness`, `colorSelectionMode`.

### A11 — Aurora Flow

**Look:** Slowly evolving bands of purple, blue, cyan, and green drift and blend across the strip.

**Behavior:** Use low-frequency spatial gradients and time-varying phase/noise to create overlapping soft color regions. Avoid high-frequency flashing. Must be visually distinct from a simple uniformly rotating rainbow.

**Parameters:** `palette`, `flowSpeed`, `spatialScale`, `blendSoftness`, `colorVariation`, `brightnessRange`.

### A12 — Particle Collision

**Look:** Two or more colored particles travel toward each other, producing a brief flash where they meet.

**Behavior:** Initialize particle positions and velocities in one dimension. Detect when particle positions cross or are sufficiently close. On collision, emit a short local flash and choose bounce-through, reflect, or reset behavior. Support a fixed two-particle preset first, then optionally more particles.

**Parameters:** `particleCount`, `particleColors`, `particleWidth`, `speed`, `collisionFlashColor`, `flashLifetimeMs`, `collisionMode`, `trailLength`.

## Shared configuration and acceptance criteria

1. All 19 effect IDs are implemented, documented, and selectable independently.
2. Every renderer returns **exactly N RGB triplets**, never a matrix. RGB values must be finite integers in `[0,255]`.
3. Effects support `N=1`, short strips, and longer strips without index errors or divide-by-zero issues.
4. Time-dependent motion uses elapsed time; tests with different frame rates produce visually equivalent positions and durations.
5. Continuous audio features are clamped to `[0,1]` and smoothed; discrete onsets create one event per trigger.
6. No music-reactive effect requires BPM, beat phase, or perfect beat tracking.
7. Autonomous effects do not inspect or depend on audio inputs.
8. A01 supports exactly the requested one/two/three moving dark-gap configurations, with wrap and bounce options.
9. No effect requires multiple LED strips, 2D coordinates, or vertically stacked pixels.
10. Provide unit tests for edge cases, time stepping, wrap/bounce boundaries, reproducible randomness, and event retriggering.
11. Provide a simple software preview/test harness capable of displaying one horizontal row of colored squares for each effect; allow choosing an effect and adjusting parameters. A synthetic rhythm source can exercise M01–M07.
12. Keep output generation separate from WS2815 transport and hardware brightness/power constraints.

## Suggested Codex task

> Implement the 19 single-strip RGB effects described in this specification. Start by proposing a small, extensible renderer interface and state model, then implement each effect with configurable defaults and deterministic tests. Keep effects independent of hardware transport and audio feature extraction. Generate one RGB array per frame, and include a simple horizontal-strip preview harness. Do not introduce a 2D matrix abstraction or assume multiple strips. Preserve the exact M01–M07 and A01–A12 IDs.
