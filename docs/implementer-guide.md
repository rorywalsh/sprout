# Sprout — Implementer Guide

Audience: runtime adapter authors (Unity, Godot, Unreal, custom engines).

This guide is keyed by the requirement IDs in [`spec.md`](../spec.md). A conforming runtime must
implement the numbered rules; this page tells you what that means in code and how to prove it with
the conformance suite.

## Scope and conformance

Sprout is a bank format, not an engine. A runtime loads `bank.json`, decodes the referenced audio and
plays **events**. Audio samples are engine-specific; the observable contract is the semantic
observation log (`CON-2`). Join the suite over the JSON-lines protocol in
[`conformance/PROTOCOL.md`](../conformance/PROTOCOL.md), then run:

```sh
pnpm conformance -- --adapter "my-runtime --fixture-stdin"
```

A fixture passes when your log matches `expected.json` exactly, in order. Start with the action and
timeline fixtures, then scatter; do not skip a failing fixture by tightening capabilities.

## Minimum viable runtime

Implement these before the formatter/authoring side:

1. Parse `bank.json` and resolve bundle-relative audio paths (`BANK-1`, `BANK-6`).
2. Decode WAV and Ogg Vorbis at 48 kHz (`BANK-4`, `BANK-10`).
3. Build one voice per event instance, mixing layers through group buses and FX (`GRP-3`, `LAY-4`).
4. Action events: weighted variation-pool selection, four modes and the event retrigger cooldown
   (`PLA-1…PLA-7`, `EVT-13`).
5. `maxVoices` with `oldest`/`newest`/`quietest`/`reject` and a voice-stolen observation (`EVT-6`).
6. Timeline transport: segments, loops, linear progression, jumps and completion (`SEG-1…SEG-7`,
   `JMP-1…JMP-6`).
7. Scatter scheduling from the seed, including `maxConcurrent`, rate changes and span clipping
   (`SCT-1…SCT-8`).
8. Parameter bindings, the two timeline envelope domains and monotonic elapsed time (`PAR-*`, `ENV-*`).
9. Capability declaration and the observation log (`EVT-9`, `CON-2`).

Anything not in that list can be stubbed for a first fixture run, but must fail loudly rather than
mute silently (`FX-4`, `BANK-10`).

## Loading a bundle

A bundle is a directory containing `bank.json` plus the audio it references. Resolve paths relative
to that directory, reject `..` and absolute paths, and sniff containers from bytes — never trust the
extension (`BANK-13`).

In Node, the reference loader is:

```ts
import { loadBankFromDirectory } from '@sprout/player/node'

const { bank, directory, warnings } = loadBankFromDirectory('path/to/bundle')
```

In an engine, validate first (the validator is the source of truth for diagnostics), then build
indices by event id, layer id and group id. Do not repair invalid documents at load time: report the
validator's pointer and code (`BANK-7`).

## Triggering events

An action event fires and forgets (`EVT-1`). Its return value is the rejection signal: `true` when a
voice started, `false` when it was refused by the `reject` steal policy (`EVT-6`) or by the event
retrigger cooldown (`EVT-13`).

`cooldownSec` is shared across every caller of the event. After an accepted start, further triggers
return `false` until the window elapses; an existing voice keeps playing, and the rejected trigger is
never delayed or queued. Log an `event_cooldown` observation when this happens.

A timeline event starts an instance and returns an instance id (`EVT-2`, `EVT-3`). Each instance owns
its voices, parameters and FX state; playlist selection state is shared per `(eventId, layerId)` for
the runtime's lifetime (`EVT-5`, `PLA-6`).

## Voices and stealing

`maxVoices` bounds concurrently sounding voices **of one instance**, not one event or the whole bank
(`EVT-6`). On overflow:

| Policy | Behaviour |
| :--- | :--- |
| `oldest` | Stop the earliest-started voice |
| `newest` | Stop the most recently started voice |
| `quietest` | Stop the lowest instantaneous level, or oldest if unknown |
| `reject` | Return failure and leave voices unchanged |

Log a `voice_stolen` observation before the replacement starts. `stopVoice`/`stopTimeline` fade out
(50 ms in the reference) and must be idempotent for unknown ids (`EVT-8`).

## Layers and variation pools

A layer is exactly one of `audio`, `playlist`, `scatter` or `generator` (`LAY-2`). Run all layers
concurrently, within their `[startTime, startTime + duration)` span (`LAY-1`, `LAY-3`).

Variation-pool modes (`PLA-1…PLA-7`):

- `random` — weighted pick; `avoidImmediateRepeat` removes the last item while alternatives exist.
- `shuffle` — weighted shuffle dealt without replacement, reshuffled when empty, no boundary repeat.
- `round_robin` — declared order, cycling, weights ignored.
- `concurrent` — start every item; weights and avoid-repeat are ignored.

Playlist items may also carry a named `group`, and the playlist may declare a `selector` (trigger
argument name) and `defaultGroup` (`PLA-8…PLA-11`). On trigger, resolve eligible items in this order:
items in the group named by the selector argument → items in `defaultGroup` → ungrouped items → no
selection. Selection mode, weights and avoid-repeat apply only within the eligible items. Keep
selection state per `(eventId, layerId, resolvedGroup)` so surfaces do not disturb one another, and
snapshot the resolved group at trigger time so overlapping voices retain their own group. If a
supplied group label is unknown, fall back and log the `PLA_GROUP_FALLBACK` diagnostic. Selector
names are shared across layers, so one argument can drive several playlist layers; a playlist with
no selector ignores selector arguments and behaves as before.

Selection state survives one-shot triggers (`PLA-6`). Trigger suppression is event-level: reject a
new action instance inside `cooldownSec` (`EVT-13`). The game may also suppress calls before calling
`trigger`; the bank never queues or delays them.

Runtime API sketch for variation groups:

```ts
runtime.trigger('evt_footsteps', now, { selectors: { surface: 'concrete' } })
```

## Scatter

Scatter keeps spawning items while the playhead is inside the layer span (`SCT-1`). Schedule from
`seed + event + layer + pass`, never wall time:

- first spawn occurs one interval after the entry point;
- interval jitter is ±`spawnRateRandom` of the nominal interval;
- `maxSpawnCount` caps the pass; `maxConcurrent` skips and **logs** overflow rather than stealing;
- entering mid-span spawns for the remainder, and tails may ring past the span but not past the event
  end;
- a `spawnRate` parameter of 0 silences the layer and must not fire missed intervals retroactively.

Sample item, pan, gain and pitch in that order, once per spawn (`SCT-4`). Spawns are sources inside
the layer voice and do not consume `event.maxVoices` (`SCT-6`).

## Segments and transitions

Segments are half-open `[start, end)`; gaps are legal and playable (`SEG-1`, `SEG-2`). Linear
progression is a playhead move only: no new voice, no crossfade, no log beyond `segment_enter`
(`SEG-6`). A looping segment seeks to its start with no fade (`SEG-5`).

A jump always lands at the destination segment's start (`JMP-5`):

- start the destination voice at that start;
- fade the source out over `crossfadeSec` (event default) with an equal-power law;
- `crossfadeSec = 0` is a hard switch, still bounded by `edgeFadeSec`;
- unknown segment ids are a no-op plus a diagnostic, never a stopped instance (`JMP-6`);
- jumps inherit parameter values and monotonic elapsed time (`JMP-3`).

## Parameters and envelopes

Parameters are the runtime interface for games (`PAR-*`). A parameter has `id`, `name`,
`defaultValue`, `min` and `max`; it has no separate `unit`. Its binding targets a scope (`bank`,
`event`, `layer`, `group`, `fx`) and exactly one of:

- `property` — a core property from [`schema/properties.json`](../schema/properties.json), applied in
  that property's unit and legal range;
- `providerParam` — a parameter declared by the provider that owns the FX processor or generator
  layer, normalized 0–1.

Clamp values to `[min, max]` and smooth changes; the reference uses `setTargetAtTime(…, 10 ms)`
(`PAR-9`). A provider parameter is clamped to 0–1 and the provider performs any internal mapping.

A parameter may carry an envelope with one of two domains (`ENV-1`):

| Domain | x means |
| :--- | :--- |
| `timeline_seconds` | Monotonic seconds since instance start |
| `timeline_normalized` | 0…1 progress through the timeline |

Outside the point range the envelope holds (`ENV-5`). Timeline envelopes must keep advancing across
loops and backward jumps; do not reset them per pass (`ENV-4`). Parameter-domain envelopes were
removed in v1.

## Groups, FX and the property vocabulary

Layers route to their group bus or to the event master chain (`LAY-6`, `GRP-1`). Build FX in declared
order; a bypassed processor is skipped (`FX-2`). The v1 standard FX vocabulary is `gain`, `lowpass`,
`highpass`, `bandpass`, `peaking`, `lowshelf`, `highshelf`, `compressor`, `delay`, but support is an
optional capability profile: a runtime may implement none, some or all (`FX-4`, `FX-7`). A bank using
an unimplemented type must fail in strict mode and bypass with a warning in lenient mode; never
silently drop audio (`FX-4`).

Parameter targets must address a real processor and a binding that type supports (`FX-3`, `FX-5`).
Standard FX use `property`; extension FX use `providerParam`.

The bank contains standard processors and declared parameter values, never an authoring host's
plugin paths or opaque state (`EXP-32`). Custom engine effects live under `extensions.<vendor>.fx`
with a stable provider id and public parameters (`EXP-33`); a provider may implement the effect
directly or approximate a standard type, but the runtime contract is the extension payload.

Bank FX are **runtime FX**: each event/group processor must be targeted by at least one event-scoped
parameter (`EXP-38`). Fixed processing belongs in layer/track/item FX and is baked; an unparameterised
bank FX is an export warning. Fixed bus dynamics that must run after summing are the explicit
exception and need a visible engine-FX choice (`EXP-39`).

Each `extensions.<vendor>.fx` entry is `{ "id", "provider", "bypass"?, "params" }`: `provider` is a
stable id (for example `acme.tape`) and `params` holds only declared public values, normalized 0–1.
Never serialise a plugin path, VST/CLAP identifier or raw state chunk, and never load a provider that
is not in the registry.

## Providers, capabilities and generator sources

A provider package has a manifest with a stable `id`, kind (`effect` or `source`), version, ABI
version, content hash, channels and public parameters (`PRV-1`, `PRV-2`). The bank stores only the
provider id and declared values. Load only providers from the explicit local registry, verify the
hash and ABI, and report missing/mismatched providers as diagnostics (`PRV-3`).

Scan the registry once when the runtime instance is created and verify each manifest's platform
binary hash without executing it. Open a library only when a bank actually references that provider,
then probe `sprout_provider_abi_version` before the first `create`. Never load or unload a provider
from the audio thread, and never hot-reload in v1: adding a package requires reinstantiation.

The manifest formats are vendored as
[`schema/provider.schema.json`](../schema/provider.schema.json) and
[`schema/capabilities.schema.json`](../schema/capabilities.schema.json), with examples under
`schema/examples/providers/` and `schema/examples/capabilities/`. The native SDK, C ABI and C++
helper live in [`sdk/`](../sdk/README.md).

`provider.json` requires:

- `id`, `name`, `kind` (`effect` or `source`), `version`, `abiVersion`;
- `binaries[]` with `platform`, package-relative `path` and a `sha256:<64 hex>` content hash;
- `channels` (`in`, `out`; sources have `in: 0`);
- `parameters[]` with `id`, display `label` and normalized `default` (0–1);
- optional `description`, `latencySamples`, `tailSeconds`.

`capabilities.json` requires `name`, `kind` (`runtime` or `preview`), `codecs`, `standardFx` and
`providers`. `standardFx` may be empty for a zero-FX runtime; `providers` may be empty when none are
installed. Provider entries carry `id`, `version` and `hash`, so a packaging check can compare the
bank's requirements with the target's actual set (`PRV-5`, `PRV-6`).

Run `pnpm manifests:check` to validate every manifest example.

Effect providers process planar float32 blocks; source providers are created per trigger with a
deterministic seed and report when finished. `process` must not allocate, lock or perform file I/O
(`PRV-4`).

A runtime publishes a capability manifest with its codecs, optional standard FX types and provider
ids (`PRV-5`). Compatibility is `bank requirements ⊆ target capabilities`; preview is one optional
target, and export/bank loading must work without it (`PRV-6`, `EXP-35`).

In v1, generator sources are action-only, one-shot and non-seekable; playlist/scatter generator
items, seeking, looping and offline baking are deferred (`SRC-2`, `SRC-6`, `PRV-8`).

## Codecs and audio formats

Required: PCM WAV and Ogg Vorbis at 48 kHz (`BANK-4`, `BANK-10`). Optional: Opus, FLAC, MP3 — declare
what you support. MP3 in a looping layer warns because encoder padding has no reliable trim
(`BANK-11`). Sniff containers; a `.wav` that contains Ogg must be rejected (`BANK-13`).

Looped audio must be gapless at the sample level (`AC-8`). Do not resample inside a loop seam.

## Capabilities declaration

Expose at least:

```ts
interface AdapterCapabilities {
  codecs: string[]      // e.g. ['wav', 'ogg']
  standardFx?: string[] // optional; e.g. [] for a zero-FX engine
  providers?: string[]  // stable provider ids, e.g. ['acme.tape', 'cats.donkey']
}
```

The reference runtime exposes the same information as `runtime.supportedCodecs` and
`runtime.supportedFxTypes`. Standard FX are optional: an adapter may declare none. Capabilities are
declarative; the runner still runs every applicable conformance profile (`CON-5`).

## Observation log and fixtures

Emit semantic observations, not samples (`CON-2`):

`segment_enter`, `segment_loop`, `segment_exit`, `timeline_end`, `jump`, `variation`, `spawn`,
`spawn_skipped`, `voice_start`, `voice_stolen`, `cooldown_override`, `event_cooldown`,
`diagnostic`.

The exact fields and the process protocol are in
[`conformance/PROTOCOL.md`](../conformance/PROTOCOL.md). Point your adapter at the suite in
`conformance/fixtures/`; the reference implementation lives in `conformance/runner/src/reference.ts`.

## Runtime API

The TypeScript reference runtime is usable directly:

```ts
import { createRuntime } from '@sprout/player'
import { loadBankFromDirectory } from '@sprout/player/node'

const { bank, directory } = loadBankFromDirectory('conformance/fixtures/action-footsteps')
const context = new AudioContext()
const runtime = await createRuntime(context, bank, {
  seed: 1,
  loader: {
    async load(path) {
      return (await fetch(`${directory}/${path}`)).arrayBuffer()
    },
  },
})

runtime.trigger('evt_footstep_gravel', context.currentTime)

const tick = (): void => {
  runtime.update()
  requestAnimationFrame(tick)
}
tick()

// Capabilities for an adapter handshake.
console.log(runtime.supportedCodecs, runtime.supportedFxTypes)

// Stops fade and are safe to repeat.
runtime.stopVoice('unknown')
```

Timelines use the same runtime: `startTimeline(eventId, at)` returns an instance id, `goto(id,
segmentId, at, { crossfadeSec })` jumps it, and `stopTimeline(id, at)` fades it out. Parameter calls
use the names declared in the bank (`setParameter(name, value)`); event ids and segment ids come from
that bank.

## Extension blocks

`extensions` is ignored by the core format (`EXT-1`, `EXT-2`). Vendor blocks use a lowercase slug;
their contents never affect core playback. A Csound adapter may read:

```json
{ "extensions": { "csound": { "instrument": "rain", "channel": "density" } } }
```

Removing the block must leave playback identical (`EXT-4`). Game-engine handles (prefabs, emitters)
belong there too, not in core fields (`SCT-7`).
