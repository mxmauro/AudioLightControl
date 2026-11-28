# Effect Director — Hybrid Music-Aware Scheduler

## Objective
Implement a reusable **Effect Director** that automatically selects, schedules, and transitions between effects for configured IoT lighting devices. Keep configuration minimal: the user declares an allowed effects playlist and minimum/maximum durations; engine logic decides when, what, and how to transition.

**First step for Codex:** inspect the existing repository, its configuration schema, effect interface, audio processor, renderer, device routing, and tests. Adapt this specification to existing conventions; do not introduce parallel architectures or rename existing effect IDs unnecessarily. Present an implementation plan before substantial refactoring.

## Constraints and principles
- Preserve existing single-effect configurations and behavior; rotation is opt-in.
- Each device has its own allowed effects, current effect, effect state, director state, and transition state.
- Share music analysis and musical timing across devices. Never infer beat confidence from instantaneous amplitude alone.
- Director is independent of physical output type. Analog 5050 produces **one RGB color for the whole strip**; WS2815 produces an RGB array; DMX can be supported later through the existing fixture renderer.
- Only select effects compatible with the target fixture. Validate configured IDs at startup; report unknown/incompatible effects clearly.
- No network/protocol changes are needed for scheduling. Keep scheduling and blending in the controller; use existing output paths.
- Timing must use a monotonic clock and elapsed time, not frame counts or wall-clock timestamps.
- Effect implementations should not decide when they are replaced.

## Minimal configuration
Example YAML (adapt to existing configuration format and naming):

```yaml
device: patio-rgb
type: led-5050

effects:
  - breathing-light
  - double-pulse
  - palette-crossfade
  - musical-tension
  - rhythm-gate

rotation:
  enabled: true
  minDuration: 20s
  maxDuration: 90s
```

Configuration contract:
- `effects`: nonempty ordered allowlist of compatible effect IDs; one entry means no rotation is needed.
- `rotation.enabled`: defaults to false to preserve backward compatibility.
- `minDuration`: earliest eligible switch time, measured since last completed transition.
- `maxDuration`: deadline for beginning a switch; require `maxDuration >= minDuration` and both positive.
- If both legacy `effect` and new `effects` are supported, define precedence explicitly: when rotation is enabled, `effects` is the allowlist and the legacy `effect` may be used as initial effect only if included; otherwise reject invalid combinations. When rotation is disabled, retain legacy behavior.
- Avoid exposing musical scoring, trigger weights, transition policies, or effect metadata in the device configuration in v1.

## Runtime components

### 1. Music Context Analyzer (shared)
Consumes the existing audio features (bass, mids, treble, total energy, onset events, and beat/phase/confidence if available). Produces a small, smoothed context:
- energy level: `quiet`, `normal`, `high`
- trend: `falling`, `stable`, `rising`
- reliable beat/downbeat event and confidence when available
- sustained silence state, separate from missing audio input
- significant energy-shift event, debounced

Start with robust rolling windows, adaptive thresholds, attack/release smoothing, hysteresis, and minimum dwell times. Do not claim reliable song-section or drop detection without an existing detector. A musical-boundary trigger is optional when confidence is insufficient.

### 2. Effect Metadata Registry
Provide static metadata alongside each registered effect, not in the device configuration. Example:

| Effect | Energy fit | Character | Suggested switch-in |
|---|---|---|---|
| Breathing Light | quiet | calm/continuous | crossfade |
| Palette Crossfade | quiet/normal | atmospheric | crossfade |
| Musical Tension | rising | buildup | fade or beat cut |
| Double Pulse | normal/high | rhythmic | beat-aligned cut |
| Rhythm Gate | high | sharp/rhythmic | beat-aligned cut |

Metadata is advisory, not a hard exclusion; allow random exploration. Keep compatibility information authoritative. Populate the registry from actual existing effect implementations and IDs rather than assuming the example names exist.

### 3. Effect Director (per device)
Maintains:
- `currentEffect`, `nextEffect`, elapsed time since transition completion
- state: `PLAYING`, `ELIGIBLE`, `TRANSITIONING`
- recent effect history and cooldowns
- optional scheduled transition deadline / pending opportunity
- seeded PRNG for reproducible tests

Algorithm:
1. Start the initial compatible effect and enter `PLAYING`.
2. Before `minDuration`, do not auto-switch. Keep rendering the active effect.
3. At `minDuration`, enter `ELIGIBLE`. Observe musical context for a favorable moment. Optionally choose a randomized preferred target time between min/max to avoid deterministic repetition; never let it override a strong musical opportunity or hard deadline.
4. At an appropriate event (reliable beat/downbeat, sustained energy shift, return from silence, etc.), choose the next effect using music-fit scoring plus variety/recent-history penalties, followed by weighted random selection. Never choose the current effect when another compatible choice exists.
5. Choose transition style according to outgoing/incoming characteristics and current context; start `TRANSITIONING`.
6. At completion, commit the new effect, update history, reset elapsed duration, return to `PLAYING`.
7. At `maxDuration`, initiate a switch even without musical cues. An imminent beat may be used only if this does **not** violate the maximum deadline. Missing or unreliable beat data must never stall rotation.

Silence handling:
- Distinguish true sustained low audio energy from unavailable capture data.
- Silence may prepare an effect change, but prefer committing on audio resumption when within the deadline; otherwise use a smooth autonomous transition by the deadline.
- Silence should not cause rapid repeated switches.

Selection:
- Score each compatible candidate for music fit, diversity, and recent-play penalties.
- Convert scores into nonzero bounded weights; choose randomly among candidates with the seeded PRNG.
- Avoid recent repeats where alternatives exist, but gracefully relax restrictions for short playlists.
- Separate **which effect** scoring from **when to switch** scoring.

### 4. Transition Engine (per device)
Initial styles:
- `crossfade`: blend outgoing and incoming render outputs with eased alpha.
- `hard-cut`: instant replacement, preferably on a reliable beat when available.
- `flash` (optional in v1): very short brightness/color accent, with bounded intensity; avoid sustained full-white output.

For crossfade, render both effect instances at the same timestamp and blend:

`output = (1 - alpha) * outgoing + alpha * incoming`

Use a smooth easing curve for alpha. Prefer linear-light RGB blending if the renderer exposes the appropriate conversion; avoid unnecessary color conversion across unrelated output paths. For 5050 blend one RGB tuple; for WS2815 blend corresponding pixels and define behavior for differing pixel counts using the fixture's actual configured length. Apply output brightness/current limits **after** compositing, using existing safeguards.

Each effect instance has independent mutable state. Initialize the incoming effect before rendering it, and never reset the outgoing effect prematurely. Define effect lifecycle (`create/reset/update/render/dispose` or existing equivalent). Keep rendering frame-rate independent using delta time.

Manual overrides must preempt auto-rotation safely. A config reload or device disconnect during transition must not leak instances or leave stale output. Prefer finishing or cancelling an in-progress transition deterministically; do not stack unlimited transitions.

## State machine

```mermaid
flowchart TD
  P[PLAYING] -->|minDuration elapsed| E[ELIGIBLE]
  E -->|musical opportunity| T[TRANSITIONING]
  E -->|maxDuration deadline| T
  T -->|transition complete| P
  P -->|manual override or reload| R[RECONCILE]
  E -->|manual override or reload| R
  T -->|manual override or reload| R
  R --> P
```

## Transition choice guidelines

| From / to | Preferred behavior |
|---|---|
| Calm → calm | gentle crossfade, ~1–2 s |
| Calm → rhythmic | fast crossfade or beat-aligned cut |
| Rhythmic → calm | fade into incoming effect, not necessarily black |
| Rising-energy → high-energy | beat-aligned cut, optional brief flash |
| No reliable musical timing | smooth crossfade or deadline cut |

Durations and thresholds above are engine defaults and should be tuned in code, not mandatory user config. Avoid prolonged blackout during transitions.

## Multi-device behavior
- Share the same immutable music-context snapshot and monotonic timebase per render tick.
- Maintain independent playlists, eligibility windows, effect states, and choices per device.
- Allow future grouping/scene scheduling, but **do not implement scenes in v1**.
- The same musical event may trigger transitions for multiple devices; synchronization must not require identical effect choices.

## Reliability and edge cases
- No audio input: autonomous effects remain functional; use time-based fallback. Music-reactive effects must degrade gracefully according to existing behavior.
- Silent music: treat as a legitimate context, not as capture failure.
- Very short playlists: one effect never transitions to itself; two effects alternate without deadlock.
- Config errors: reject invalid durations/IDs and preserve known-good behavior when possible.
- Device offline: avoid accumulating unbounded queued transitions; reconcile on reconnect.
- CPU load: render only active effect and incoming effect during crossfade; release old state afterward.
- Time jumps / long frame stalls: monotonic elapsed time, clamp unsafe deltas for animation integration, enforce deadline semantics.
- No unwanted all-black periods, accidental full-brightness flashes, or repeated rapid switching.

## Testing and observability
Implement deterministic unit tests with a fake monotonic clock, seeded RNG, fake audio contexts, and stub effects:
1. Backward-compatible single-effect configuration.
2. No transition before minDuration.
3. Transition at a suitable opportunity after minDuration.
4. Forced transition by maxDuration with no audio/beat.
5. Silence vs audio capture failure.
6. No immediate repeat when alternatives exist.
7. Correct fallback for 1- and 2-effect playlists.
8. Correct alpha endpoints and smooth crossfade; one RGB tuple for 5050, correct per-pixel blend for WS2815.
9. Manual override/config reload during transition.
10. Same seed and input sequence yield deterministic selection.
11. Invalid/incompatible effects and durations rejected.
12. State cleanup, bounded CPU/memory, and frame-rate-independent output.

Add structured debug logs/metrics for device ID, current/next effect, elapsed duration, reason for switching, selected transition, music context, and skipped opportunities. Avoid high-volume per-frame logs by default.

## Suggested implementation phases
1. **Repository reconnaissance:** map existing config, effects, renderer, audio data, and device communication; propose exact integration points.
2. **Config + registry:** minimal playlist/rotation fields, compatibility validation, metadata.
3. **Director:** monotonic state machine, min/max deadlines, weighted selection, recent-history avoidance, deterministic tests.
4. **Transitions:** hard cut and crossfade, fixture-agnostic blending, lifecycle, override/reload handling.
5. **Music context:** reuse existing features; add smoothed energy/trend/silence and beat-aware opportunities with confidence/fallback.
6. **Integration + tests:** connect to current render loop, verify 5050 and WS2815 behavior, benchmark.

## Explicit instructions to Codex
- Inspect and respect the existing codebase before changing interfaces.
- Produce a concise plan identifying files and interfaces to modify.
- Keep user-facing configuration small and backward-compatible.
- Do not implement a full song-structure AI, scene manager, or new network protocol in the first version.
- Favor small composable units, deterministic tests, and a minimal change set.
- Preserve the distinction between music-dependent **effect selection** and event-dependent **transition timing**.
- Report assumptions, behavior of legacy configuration, and any limitations after implementation.
