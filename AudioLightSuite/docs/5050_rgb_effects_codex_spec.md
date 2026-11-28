# Analog RGB 5050 Strip — Effects Specification for Codex

## Goal and hardware constraints

Implement **nine new effects** for a conventional analog, common-anode RGB 5050 strip controlled by three PWM channels (R/G/B). **Every LED receives the same RGB value at any instant.** Each renderer returns one `RGB8 {uint8_t r,g,b}` (or normalized linear RGB triple), **not** an array of per-pixel values. No gradients along the strip, spatial chases, independently lit segments, or WS281x-specific features.

This specification excludes **Kick Punch**. Preserve the two existing effects (audio-energy-modulated rotating hue and hi-hat/cymbal response); do not reimplement or overwrite them. Add the five? No: **four new music-reactive effects** and **five autonomous effects**, nine total.

## Required interface and architecture

- Implement in the existing PC-side controller's effect/render layer; adapt to the repository's language, types, and conventions. Do not add a new firmware transport or duplicate device drivers.
- Each effect consumes elapsed time (`dt` in seconds or a monotonic timestamp), its typed configuration, and optional audio features. It emits a **single** RGB color per frame. Make all transitions time-based, not frame-count-based. Maintain effect-local state where needed.
- Audio features, if available: normalized bass/mid/treble energies [0,1], overall energy [0,1], kick/beat/hi-hat onset events, optional beat phase [0,1], BPM, and optional higher-level build/drop confidence. Do not assume features that the current audio pipeline cannot provide. Degrade gracefully using energy trends, beats, or configurable fixed tempo.
- Distinguish **event** inputs (onset edges) from continuous energies. Avoid repeated triggering on an onset flag held true over multiple frames; use timestamps/IDs or edge detection.
- Define per-effect configuration with reasonable defaults, configurable palettes, speed/duration, brightness range, and transition curves. Validate and clamp inputs.
- Render in linear-light RGB where practical, then gamma-correct once at the hardware/output boundary according to existing PWM conventions; avoid applying gamma twice. Respect global master brightness, power/current caps, and any existing channel calibration. Ensure all outputs are finite and bounded.
- On effect selection, initialize/reset state predictably; optionally crossfade between effect outputs globally over 150–400 ms, without changing the effects' definitions.
- Keep updates deterministic for deterministic inputs; allow seeded randomness for tests. Avoid blocking waits, sleeps, or allocations in the real-time render loop.

## Music-reactive effects

### M01 — Frequency Dominance

**Visual:** Entire strip changes between strongly contrasting colors according to the dominant normalized frequency band, with a short controlled crossfade. Example palette: bass=red, mids=magenta, treble=cyan.

**Behavior:** Compare smoothed, appropriately normalized bass/mid/treble strengths. Use hysteresis (dominance margin and/or minimum dwell time ~100–250 ms) to avoid noisy rapid switching. Crossfade to the newly dominant band's color in ~80–250 ms. Keep a configurable brightness floor (e.g. 25–40%) so low energy doesn't turn the strip off. Optionally let total energy modulate brightness modestly, not so much that this duplicates the existing energy effect.

**Config:** band palette, smoothing, hysteresis margin, min dwell, crossfade time, brightness floor/ceiling.

### M02 — Musical Tension / Build and Release (revised)

**Visual:** A sustained, clearly illuminated base color becomes brighter and more saturated as musical intensity builds. A recognized drop produces a brief bright accent, after which the strip **returns to a visible ambient floor rather than staying black**.

**Behavior:** Maintain a slow tension accumulator based on sustained energy, upward energy trend, and (if available) increasing onset density. Use separate rise/fall constants (e.g. rise 2–8 s; fall 1–4 s). Map tension to brightness in a **nonzero range** such as 0.30–0.85 and to a contrasting palette transition (e.g. deep blue → magenta). On a confidently detected drop or sharp energy release, display a 80–180 ms bright accent, then decay to a visible base (>= 0.25) in ~0.4–1.2 s. **Never intentionally enter prolonged full-black periods**: black is reserved for an explicit blackout mode, not this effect. Add cooldown/hysteresis to prevent repeated drop flashes. If reliable build/drop detection is unavailable, use a continuous slow intensity-following mode rather than fabricating drops.

**Config:** base/accent colors, brightness floor (default 0.30), brightness ceiling, build/release time constants, drop threshold/confidence, accent duration, cooldown, decay.

### M03 — Beat-Step Color Sequencer

**Visual:** Whole strip advances through a palette on each reliable beat; color holds between beats.

**Behavior:** Trigger only on beat onset edges. Step through 3–8 distinct colors, with an optional fast 0–120 ms crossfade. Optional subdivision/step grouping (every 1, 2, or 4 beats). If beats are unavailable, optionally use a configured tempo clock, but label that mode as free-running.

**Config:** ordered palette, beats per step, crossfade duration, base brightness, optional tempo fallback.

### M04 — Rhythm Gate

**Visual:** A solid color alternates between bright and dark states in a recognizable rhythmic pattern, unlike the continuous energy effect.

**Behavior:** Use stable beat phase/BPM when available to gate a configurable 8- or 16-step pattern (e.g. `1000100010101000`). Gate ON brightness 0.7–1.0, OFF brightness default 0.08–0.20 (optionally true zero), attack 0–15 ms and release 20–80 ms. Synchronize pattern to musical beats when possible; otherwise use a clearly identified fixed-BPM fallback. Avoid phase jumps when tempo estimates update; smooth tempo changes.

**Config:** step pattern, steps per beat, duty/hold, color, on/off brightness, attack/release, tempo fallback.

## Autonomous effects (no audio dependencies)

### A01 — Breathing Light

**Visual:** Entire strip gently but visibly brightens and dims in one selected color.

**Behavior:** Periodic easing (e.g. cosine or smoothstep) between 0.15–0.95 brightness, 2–6 s per cycle; no abrupt jumps. Support asymmetric inhale/exhale durations.

**Config:** color, min/max brightness, period, easing/asymmetry.

### A02 — Palette Crossfade

**Visual:** Smooth whole-strip transitions between **high-contrast, saturated** palette colors; holds at each color so the change is perceptible.

**Behavior:** Cycle through a curated palette (e.g. cyan, magenta, blue, red), holding 0.5–2 s and crossfading over 0.5–2 s. Avoid a spatial rainbow: the entire strip always has one color.

**Config:** palette, hold duration, transition duration, brightness, interpolation mode.

### A03 — Lightning Storm

**Visual:** Irregular bursts of full-strip cold-white/blue-white flashes over a dim blue or purple ambient background.

**Behavior:** Generate randomized flash clusters with uneven inter-flash spacing, fast attack, and short decay, followed by quieter intervals. All LEDs flash together. Expose intensity and flash-density limits; no uncontrolled sustained strobe.

**Config:** ambient RGB/brightness, flash RGB/brightness, event rate, burst count, flash duration, min separation, random seed.

### A04 — Double Pulse / Heartbeat

**Visual:** Two rapid whole-strip pulses followed by a recognizable longer pause.

**Behavior:** Repeat a two-pulse envelope, e.g. first attack 20 ms + decay 120 ms, second after 180–280 ms, then pause to complete a 0.9–1.5 s cycle. Keep dim base brightness configurable; use one solid color or alternate two colors between pulses.

**Config:** base/pulse colors, pulse timing, period, brightness floor/peak, attack/decay.

### A05 — Neon Glitch (replaces Fire Flicker)

**Visual:** Abrupt, intentionally digital transitions among saturated neon colors (cyan, magenta, electric blue), with occasional brief blackouts or white accents.

**Behavior:** Use seeded randomized bursts of rapid whole-strip color changes, separated by longer stable holds. Blackouts must be brief (e.g. 20–80 ms), not long dark intervals. Include a maximum event rate and optional reduced-flash mode. Unlike Palette Crossfade, transitions are hard cuts, not gradual blends.

**Config:** neon palette, stable hold range, burst length, change interval, blackout probability/duration, white-accent probability, event-rate cap, seed.

## Visual distinctness / exclusions

- **Excluded:** Kick Punch (user decision); Bass–Treble Color Duel (overlaps Frequency Dominance); autonomous Smooth Color Cycle (overlaps existing rotating-hue effect); Fire/Candle Flicker (subtle warm flicker poorly suited to the desired electronic-music atmosphere).
- Keep the existing hi-hat response and energy-reactive rotating-color effect untouched.
- Frequency Dominance selects a **band-defined color**; Beat-Step changes color on **beats**; Musical Tension is a **multi-second buildup**; Rhythm Gate uses **rhythmic brightness gating**.
- Breathing is slow periodic brightness; Palette Crossfade is slow smooth color change; Lightning is random cold-white bursts; Double Pulse is a repeating two-hit envelope; Neon Glitch is abrupt saturated color switching.

## Testing and acceptance criteria

1. Every renderer emits exactly one valid RGB triple per frame, and the output stage applies it uniformly to all three PWM channels of the entire 5050 strip. No per-pixel buffers are required.
2. Test at variable frame rates (e.g. 30, 60, 120 FPS) and irregular `dt`; motion should follow elapsed time consistently.
3. Unit-test beat edge handling, pattern indexing, phase wrapping, brightness bounds, nonfinite audio inputs, deterministic random seeds, and effect resets.
4. For Musical Tension, simulate a 10 s buildup, drop, and 10 s low-energy passage; assert the post-drop ambient output never remains black and brightness stays at/above its configured floor except for an explicitly disabled output.
5. For Neon Glitch and Lightning, assert maximum flash rate and bounded flash duration; provide an accessible reduced-flash preset and avoid photosensitive-risk claims.
6. Include a small host-side visual preview/test harness, if the repository supports it, showing a **single uniform-color rectangle** over time per effect. Do not simulate WS2815 pixels.
7. Avoid regressions in the two existing 5050 effects, controller timing, and PWM channel mapping.

## Codex execution request

Inspect the repository's current audio feature structs, effect interface, render loop, color pipeline, and analog 5050 output path. Propose a minimal implementation plan before modifying code. Then implement the **four music-reactive effects M01–M04 and five autonomous effects A01–A05** using the project's established conventions. Preserve the two existing effects, keep effects isolated and configurable, add unit tests and a lightweight uniform-rectangle preview if feasible, and document any unavailable audio features and fallback behavior. Do not implement Kick Punch or any spatial/per-LED animation.
