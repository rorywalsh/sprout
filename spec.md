# Sprout — Engine-Agnostic Interactive Audio Bank

**Specification** — target format version `2.1.0`

| | |
| :--- | :--- |
| Status | Approved for implementation (format v2.1.0) |
| Licence | MIT |
| Machine-readable contract | `schema/audio-bank.schema.json` (to be authored; see `plan.md` §4) |
| Companion docs | `plan.md` (how), `tasks.md` (order of work) |

> This document states **what** must be true, not how to build it. Where a requirement was silent or
> ambiguous at review time, the resolution is recorded in §10 rather than being quietly invented.
> Requirement IDs (`BANK-1`, `JMP-2`, …) are stable and are referenced by the plan and tasks.

---

## 1. Purpose

A sound designer with no programming knowledge needs to author interactive game audio — footsteps,
engines, ambience, UI feedback — that behaves predictably in a game, without a middleware licence and
without hand-written DSP code.

Sprout is the toolchain that makes that possible. The designer works in REAPER with the Sprout
extension, and **export produces a bank**: a directory of audio files plus one declarative
`bank.json`. The bank describes what can be played, how layers and variations combine, where a
timeline loops or branches, and which controls the game may turn at runtime.

**A bank is a blueprint, not a player.** It contains no executable code and no engine bindings, so a
game never needs REAPER or Csound at runtime — but it does need a small **runtime adapter** that reads
`bank.json` and renders it through that engine's audio system. This specification defines three
things:

1. the bank format, which is runtime-neutral;
2. the playback contract an adapter must satisfy to be considered conforming;
3. the validation rules that reject a bank before it reaches a game.

Sprout also ships the adapters — a Web Audio player as the reference implementation and CsoundUnity
as the production target — so that designers never write the glue themselves. The format is the
product; the tools are consumers of it.

### 1.1 Audiences

| Audience | Needs from this spec | Must never need |
| :--- | :--- | :--- |
| Sound designer | Author events, variants, loops and jumps; export with one command; plain-language error messages | JSON, Csound, C++, git |
| Runtime implementer | An unambiguous playback contract, validation tooling, conformance fixtures | REAPER internals |
| Tooling developer | Stable IDs, validation rules, extension hooks | A second source of truth |

## 2. Goals

| ID | Goal |
| :--- | :--- |
| G1 | A designer with no programming knowledge can go from a REAPER project to a loadable bank without writing code or JSON. |
| G2 | The core bank format contains **no engine-specific, vendor-specific or platform-specific fields**. Anything engine-specific lives in a namespaced extension block (§6.11). |
| G3 | Playback is **deterministic and specified**: given the same bank, seed, parameter values and call schedule, every conforming runtime produces the same sequence of variation picks, segment entries and jumps. |
| G4 | Exports are **reproducible**: the same project state yields a byte-identical bundle. |
| G5 | The format is small enough that a competent developer can implement a conforming runtime in about a day. |
| G6 | The format is auditable: a bank that is structurally valid but semantically broken (dangling segment references, unreachable loops, envelope overruns) is rejected with an actionable message *before* shipping. |

## 3. Non-goals (v1)

Explicitly out of scope. Each is either deferred or belongs to a different layer.

| Out of scope | Rationale |
| :--- | :--- |
| 3D/spatial audio: position, distance attenuation, occlusion, listener, doppler | Requires a scene graph; the bank is about content, not spatialisation. Every engine already spatialises sounds, and the runtime adapter attaches spatialisation to each event voice and each scatter spawn (SCT-7). |
| Music sequencing: tempo maps, beat grids, MIDI, note-level instruments | Different problem domain; timeline segments cover adaptive music at the stem level. |
| Live Update / bidirectional profiling between REAPER and a running game | Deferred until the format is stable; see Q9. |
| Streaming from disk | v1 preloads and decodes whole files. Compressed codecs are supported (§6.1); streamed playback is not required. |
| Zip/archive packaging of a bundle | A bundle is a directory in v1; see Q20. |
| Overlapping segments (alternative content on the same span) | Segments partition the timeline; overlapping content is expressed with layers (§6.8, SEG-2). |
| Automatic transitions and transition conditions | v1.0.0 segments are host-driven. Automatic branching (`on_exit`, windows, conditions, priorities) is deferred to v1.1 (Appendix A). |
| Arbitrary DSP graphs, sends/returns, sidechains, per-layer FX chains | v1 has linear chains on groups plus one master chain (§6.9). |
| Editing `bank.json` by hand as a supported workflow | The bank is a build artefact. Hand-editing is possible but unsupported. |
| Csound/Cabbage specifics in the core schema (`.csd` bundling, channel names, grain params) | Must go in the engine extension namespace (§6.11). |
| Public hosting of the schema at a resolvable URL | `$id` is advisory in v1; see Q12. |
| Interactive parameter *sources* (game-side curve evaluation, RTPC drivers) | The runtime receives scalar values; how a game derives them is not the format's business. |

## 4. Glossary

| Term | Meaning |
| :--- | :--- |
| **Bank** | The whole exported artefact: one JSON document plus its audio files. |
| **Bank folder** | The REAPER folder that defines a bank: its identity, bank-scoped parameters and the events nested under it. |
| **Export set** | Every bank produced by one export action, published atomically. |
| **Bundle** | A directory containing `bank.json` and the `audio/` tree (plus optional extension payloads). |
| **Event** | A named playable unit. Either `action` (fire-and-forget) or `timeline` (progresses through time). |
| **Instance** | One independent run of an event: its own transport, parameter values, voice and FX state. |
| **Voice** | One concurrently sounding copy of an event instance. An instance may hold several voices during a crossfade or when `maxVoices > 1`. |
| **Layer** | A concurrently mixed component of an event (e.g. "boot heel" under "gravel scatter"). |
| **Playlist** | The bank-level name for a variation pool: a layer's pool of interchangeable variations plus the rule for choosing among them. |
| **Variation pool** | The designer-facing name for a `playlist` layer. A trigger plays one variation (or all of them in `concurrent` mode). |
| **Variation** | One audio item inside a playlist or a scatter pool. |
| **Variation group** | An optional named label on playlist items (for example `gravel` or `concrete`), selected by a trigger argument through the playlist's `selector`. |
| **Scatter** | A layer mode that spawns variations over time while the playhead is inside the layer's span, with per-spawn timing and pan/gain/pitch randomisation. |
| **Generator source** | A layer mode whose audio is produced at runtime by a registered provider (for example a procedural animal call) instead of a stored file. |
| **Segment** | A named, contiguous time span of a timeline event. The unit of looping and branching. |
| **Jump** | A host-requested move from the current segment to another, crossfading the two voices. |
| **Parameter** | A named scalar a host can set at runtime (e.g. `throttle`), bound to a core audio property or to a provider-owned parameter. |
| **Envelope** | A piecewise curve mapping a time position onto a property value. |
| **Group** | A sub-mix bus inside an event: its own gain, pan and FX chain. |
| **FX chain** | An ordered list of processors applied to a group or to the event master. |
| **Standard FX profile** | The named processor types in §6.9. A runtime may implement none, some or all; support is a declared capability. |
| **Provider** | A versioned, content-hashed local implementation of an effect or generator source. The bank stores only its stable id and declared public values. |
| **Capability manifest** | A runtime's declaration of codecs, standard FX types and provider ids; compared against a bank's requirements when a target is selected. |
| **Extension block** | A namespaced, runtime-specific payload that core runtimes must ignore. |
| **Cooldown** | A minimum time during which a scatter item will not be chosen again. Variation pools have no cooldown; action retrigger control is event-level (EVT-13). |
| **Conformance** | Passing schema validation, semantic validation and the behavioural fixtures in §8. |

## 5. System context

A bank only becomes sound through an adapter. The format is the seam between authoring and runtime.

```mermaid
flowchart LR
    subgraph Authoring[Authoring]
        A["REAPER + Sprout extension<br/>events, layers, regions, loop points"]
    end

    subgraph Bundle[Bundle: the contract]
        B1["bank.json"]
        B2["audio/*.wav, *.ogg, *.opus, *.flac"]
    end

    subgraph Runtimes[Runtime adapters]
        R1["Web Audio player<br/>reference"]
        R2["CsoundUnity<br/>production target"]
    end

    V["Validator +<br/>conformance fixtures"]

    A -->|export| B1
    A -->|export| B2
    B1 --> R1
    B2 --> R1
    B1 --> R2
    B2 --> R2
    V -.->|validates| B1
    R1 -->|observations| V
```

Three layers, strictly separated:

1. **Core format** — declarative, engine-neutral, normatively defined here.
2. **Authoring** — produces a bundle; may use REAPER-specific storage but must not leak it into core fields.
3. **Runtime** — interprets the bundle; owns voice allocation, mixing, FX and parameter binding.

## 6. Functional requirements

### 6.1 Bundle, document and audio assets (`BANK-*`)

| ID | Requirement |
| :--- | :--- |
| BANK-1 | A bundle is a directory chosen by the designer at export time. `bank.json` sits at its root. Every audio reference is a path relative to that root, using `/` separators. Absolute paths, drive letters, `..` traversal and backslashes are invalid. |
| BANK-2 | `bank.json` is UTF-8 without BOM, 2-space indented, LF line endings, trailing newline, object keys in a stable declared order. |
| BANK-3 | Required document fields are `schemaVersion`, `bankId`, `name` and `events`. `schemaVersion` is a semver string. No provenance or timestamp fields are stored in the bank; export provenance belongs to the export report (§6.10). |
| BANK-4 | A bank may reference uncompressed or compressed audio. Uncompressed assets are RIFF/WAVE PCM at 48 kHz, 16- or 24-bit, mono or stereo. Compressed assets are one of the codecs in BANK-10. |
| BANK-5 | Audio references are validated for existence, readability and a recognisable container. A missing or unreadable file is a load error naming the JSON path and the resolved filesystem path. |
| BANK-6 | Filenames are case-insensitively unique within the bundle and restricted to `[a-z0-9._-]`, so a bundle authored on Windows loads identically on a case-sensitive filesystem. |
| BANK-7 | Validation is **strict** by default: properties not defined by the schema are rejected, except inside `extensions`. |
| BANK-8 | Minor `schemaVersion` upgrades must be forward-compatible: a v1.x reader accepts v1.y for y ≤ x and ignores unknown optional fields only if it declares support for that minor. |
| BANK-9 | Identifiers are opaque strings, stable across renames, unique within their scope: `bankId` and event `id`s bank-wide; segment, layer, group, FX, playlist-item and parameter IDs within their owning event. |
| BANK-10 | Codec support is a declared runtime capability. **Every runtime must support WAV PCM and Ogg Vorbis.** Opus, FLAC and MP3 are optional. A runtime exposes its supported codecs; loading a bundle that uses an unsupported codec is an error naming the file and codec (strict) or mutes that source with a diagnostic (lenient). Silent failure is forbidden. |
| BANK-11 | Lossy assets must be **gapless**: encoder delay and padding must not intrude on a loop point. Exporters use a gapless-capable encoder and container metadata; runtimes honour container trim information. Validation warns `AUDIO_GAPLESS_UNSAFE` when a lossy asset is used in a looping layer without trim information. |
| BANK-12 | Sample rate is not assumed. Runtimes resample to their output rate; assets are authored at 48 kHz. |
| BANK-13 | A file whose container does not match its extension is an error (`AUDIO_CONTAINER_MISMATCH`); it is never guessed from the extension alone. |

### 6.2 Events (`EVT-*`)

| ID | Requirement |
| :--- | :--- |
| EVT-1 | An event has `id`, `name`, `type` (`action` \| `timeline`) and at least one layer. Optional: `gainDb`, `pan`, `pitchSemitones`, `maxVoices` (default 8), `stealPolicy` (default `oldest`), `defaultCrossfadeSec` (default 0.05), `edgeFadeSec` (default 0.005). |
| EVT-2 | `action` events have no timeline and no segments. Triggering starts every layer at `triggerTime + layer.startTime`; layers with `startTime > 0` delay accordingly. |
| EVT-3 | `timeline` events require `duration`, `startSegmentId`, at least one segment and at least one layer. `startSegmentId` must name an existing segment. |
| EVT-4 | A timeline instance maintains a transport position, a current segment and an elapsed-time clock. Elapsed time is monotonic from instance start and is **not rewound** by loops or backwards jumps (§6.5, ENV-4). |
| EVT-5 | Each event instance is independent: its own voices, parameter values and FX state. Playlist selection state is shared per event (§6.3 PLA-6). Bank-scoped parameters are shared across all instances (§6.6). |
| EVT-6 | `maxVoices` bounds concurrently sounding voices of **one instance**. When exceeded, `stealPolicy` applies: `oldest` (stop earliest-started), `newest` (stop most recently started), `quietest` (stop lowest instantaneous level, or oldest if unknowable), `reject` (refuse the trigger and return a failure to the caller). |
| EVT-7 | Event-level `gainDb`, `pan` and `pitchSemitones` are applied to the instance output after the master chain, and are the base values that event-scoped parameters may drive. |
| EVT-8 | Stopping an instance fades out over a caller-specified duration (default 50 ms, must be ≥ 10 ms to avoid clicks) and releases its voices. Stopping is idempotent. |
| EVT-9 | A runtime exposes at minimum: trigger action (with optional selector arguments, PLA-8), start timeline, jump to a segment, stop instance, set parameter, query transport (current segment, position, elapsed), query voice count and declare supported codecs and FX types. Exact API shape is runtime-specific. |
| EVT-10 | A timeline instance stops when the playhead reaches the end of the timeline, unless the final segment loops. Stopping is a normal completion, not an error. |
| EVT-11 | `defaultCrossfadeSec` is the crossfade used by jumps that do not pass an override (JMP-2). |
| EVT-12 | `edgeFadeSec` (0 … 0.1 s) is a short fade applied to the start and end of every voice, so that hard switches, truncations and stops cannot click. It is suspended for the duration of a jump crossfade, where JMP-2's ramps already shape the handover. |
| EVT-13 | `cooldownSec` (default 0) is an FMOD-style retrigger cooldown for **action** events. After an instance starts, further triggers of the same event are rejected until the cooldown elapses, measured from the last accepted start. It is shared across all callers, never delays or queues a trigger, and zero disables it. Timeline instances are started explicitly by the host and are not gated by this field. |

### 6.3 Layers, playlists, scatter and generator sources (`LAY-*`, `PLA-*`, `SCT-*`, `SRC-*`)

| ID | Requirement |
| :--- | :--- |
| LAY-1 | Layers within an event are mixed concurrently. Layer time is **absolute on the event timeline**: a layer is audible only within `[startTime, startTime + duration)` of the event timeline; absent `duration`, until its audio ends. |
| LAY-2 | A layer has exactly one of `audio` (single file), `playlist` (one variation per trigger), `scatter` (variations spawned over time, §6.3) or `generator` (runtime-produced source, §6.3). None or more than one is invalid. |
| LAY-3 | When a voice enters the timeline at a segment start (the initial start, or a jump), layers whose span contains that point begin **partway into their source file** by `entryTime - layer.startTime`; layers that ended before the entry point are skipped; layers starting later begin when reached. |
| LAY-4 | Per-layer `gainDb`, `pan`, `pitchSemitones` are applied at layer level, combined with the variation's own bank gain/pitch when present and the event-level values. In the REAPER authoring path, item/take volume, pan and pitch are fixed trims baked by export (EXP-11), not variation gain/pitch runtime fields. |
| LAY-5 | `pitchRandomSemitones` is symmetric (`±n`), `gainRandomDb` is downward-only (`0` to `-n`). Randomisation is sampled **once per voice start**, per layer, and the sampled values are stable for that voice's lifetime. |
| LAY-6 | Layers may declare `groupId` to route into a group bus; absent, they route to the event master chain (§6.9). An unknown `groupId` is a validation error. |
| LAY-7 | A layer with `duration` shorter than its audio is truncated (short fade to avoid a click). The runtime does not loop layers implicitly. |
| PLA-1 | Playlist `mode` is one of `random`, `shuffle`, `round_robin`, `concurrent`. |
| PLA-2 | `random` picks a weighted-random item each time, honouring `avoidImmediateRepeat` when the pool has more than one item. |
| PLA-3 | `shuffle` deals the pool in a weighted-shuffled order and reshuffles once exhausted, never repeating the boundary item when `avoidImmediateRepeat` is true. |
| PLA-4 | `round_robin` advances through items in declared order, cycling, ignoring `weight`. |
| PLA-5 | `concurrent` starts **all** items simultaneously at layer start; `weight` and `avoidImmediateRepeat` are ignored. All items are expected to be the same length (Q7). |
| PLA-6 | Selection state (shuffle order, round-robin cursor, last pick) is per **event ID and layer ID**, shared by all instances and voices of that event for the runtime's lifetime, and reset only when the bank is (re)loaded. This is what makes variation avoidance meaningful for one-shot action events. |
| PLA-7 | A playlist item's `weight` is relative within its playlist and must be > 0. Weights are not renormalised across layers. |
| PLA-8 | A playlist may declare an optional `selector` (a trigger-argument name matching PAR-2), and its items may carry an optional `group` label (GroupName). Every variation group in a playlist requires a declared `selector`; a playlist with no grouped items and no selector behaves exactly as in PLA-1…PLA-7. |
| PLA-9 | A trigger supplies optional selector arguments as a name-to-group-label map. For each playlist layer with a selector, eligible items are those whose `group` matches the supplied argument value. If the argument is omitted or names no group in that playlist, the runtime falls back in order to the layer's `defaultGroup`, then to ungrouped items, then to no selection. `defaultGroup`, when present, must name a group label that exists in the playlist. |
| PLA-10 | Selection mode, weights and `avoidImmediateRepeat` apply only within the eligible items. Selection state is per `(eventId, layerId, group)` — where the group key is the resolved group label, or empty for ungrouped items — so switching groups does not disturb another group's shuffle order, round-robin cursor or last pick. A trigger snapshots its resolved group when the instance starts; overlapping voices keep their own snapshot. |
| PLA-11 | An invalid selector value that falls back logs a `PLA_GROUP_FALLBACK` diagnostic naming the layer and requested group. An ungrouped playlist ignores selector arguments; selector names are shared across layers by name, so one trigger argument can drive several playlist layers at once. |

**Scatter (`SCT-*`).** A variation pool (the `playlist` layer mode) chooses one variation per
trigger, like a multi-instrument. A
**scatter** keeps emitting variations while the playhead is inside its span, and its spawns overlap:
think rain, crickets, crowd chatter, distant impacts. It is the one layer mode whose content cannot be
represented by REAPER's linear playback, because the spawns do not exist until the runtime generates
them. Scatter is part of v1.0.0 (Q24): it adds a layer variant rather than a new subsystem, reusing
`PlaylistItem`, selection state and parameter targeting.

| ID | Requirement |
| :--- | :--- |
| SCT-1 | `scatter` is a layer mode for generative layers: instead of one variation per trigger, it spawns variations repeatedly while the playhead is inside the layer's span. A scatter layer requires `startTime` and a finite `duration`, and carries an `items` pool reusing `PlaylistItem`. |
| SCT-2 | Spawn scheduling is deterministic: spawn times derive from the runtime seed plus event, layer and pass identity, never from wall-clock time. The nominal interval is `1 / spawnRate`; `spawnRateRandom` jitters each interval by ± that fraction, uniformly. The first spawn of a pass occurs one interval after the entry point, so entering a layer never fires a spawn immediately. `maxSpawnCount` (0 = unlimited) caps the total for the pass. |
| SCT-3 | Spawns occur only while the playhead is inside `[startTime, startTime + duration)`. A voice entering mid-span spawns for the remainder, consistent with LAY-3. A spawn's audio may ring past the span but is truncated at the event end. |
| SCT-4 | Each spawn selects an item using the scatter's weights, `avoidImmediateRepeat`, `cooldownSec` and the shared selection state, and samples pan from `±panSpread`, gain from `0 … -gainRandomDb`, and pitch from `±pitchRandomSemitones`, once per spawn, in a documented order (item, pan, gain, pitch). The item's own `gainDb` and `pitchSemitones` are added to those per-spawn values. |
| SCT-5 | `maxConcurrent` bounds simultaneously sounding spawns within the layer. When it is reached, the spawn is skipped and logged; spawns are never stolen, because a stolen raindrop is more noticeable than a missing one. |
| SCT-6 | Spawns are sources inside the layer's voice, not new event voices: they do not consume `event.maxVoices`, but they do count against the runtime's global source budget (NFR-4). |
| SCT-7 | The bank carries no position, emitter or listener data. Each spawn is an independent, addressable source with its own lifecycle, so a runtime may attach spatialisation or a game object to it. A 3D runtime may use `panSpread` as stereo width around the emitter or ignore it; per-spawn gain and pitch remain normative. |
| SCT-8 | `spawnRate` is a layer property (§6.7), so a game parameter can thin or thicken a scatter at runtime without editing the timeline. Driving it to 0 silences the layer: no spawn is scheduled and preview realises no items (EXP-23). Intervals that elapsed while the rate was 0 are dropped, never fired retroactively, so enabling a scatter cannot produce a burst. That is the supported way to gate a scatter on a game parameter. The schedule stays anchored to the layer's timeline start, so gating changes density without restarting the phase (Q25). |
| SCT-9 | `cooldownSec` (default 0) sets a minimum interval before the **same** scatter item may spawn again, measured from its last spawn. Cooldown is **best effort**: items inside their window are excluded from selection; if every candidate is cooling down, cooldown is ignored, the normal mode decides, and a `cooldown_override` observation is logged. |
| SCT-10 | Scatter cooldown subsumes `avoidImmediateRepeat` when both are set. Setting a cooldown on a single-item scatter makes repeated spawns deterministic but still spaced, never silent. |

**Generator sources (`SRC-*`).** A generator layer produces its audio at runtime through a registered
provider instead of an audio file. This is how a procedural animal call, synth or physically modelled
source can be authored and auditioned without firing up the game engine: the designer installs the
same provider package the game uses.

| ID | Requirement |
| :--- | :--- |
| SRC-1 | A generator layer is `{ "provider": "<stable id>", "params": { ... } }`. `provider` names a registered source provider; every value in `params` is a declared public provider parameter, normalized 0–1. A generator layer is mutually exclusive with `audio`, `playlist` and `scatter` (LAY-2). |
| SRC-2 | In v1.0.0 a generator layer is permitted only in an `action` event and is one-shot. Each trigger creates an independent provider instance after the layer's `startTime`; the instance renders until it reports finished or the event instance stops. |
| SRC-3 | The provider id resolves through the runtime's versioned, hash-pinned provider registry (PRV-1…PRV-3). The bank never contains a library path, binary name or opaque provider state. A missing or mismatched provider is an unsupported diagnostic in lenient mode and a load error in strict mode; it must never crash audio. |
| SRC-4 | The runtime supplies a deterministic seed derived from the runtime seed, event id, layer id and trigger identity. A provider that uses randomness must derive it from that seed so preview and game repeat the same result for the same call schedule. |
| SRC-5 | Generator output is treated like any other layer source: layer gain/pan/pitch, group routing, event gain/pan, edge fades, `maxVoices` and steal policy apply unchanged (LAY-4…LAY-7, GRP-3, EVT-6). |
| SRC-6 | v1.0.0 defines no seeking into a generator, no looping of a generator and no offline baking. Those are deferred until the action-only runtime path is proven. Export writes the generator descriptor as a runtime source and produces no audio asset for that layer. |

### 6.4 Parameters (`PAR-*`)

| ID | Requirement |
| :--- | :--- |
| PAR-1 | A parameter has `id`, `name`, `defaultValue`, `min`, `max`; optional `label`, `target`, `envelope`. |
| PAR-2 | `name` is the addressable key used by host code and game logic. It must match `[A-Za-z_][A-Za-z0-9_]{0,63}` so it can be mapped onto Csound channels, Web Audio node params and Unity property names without escaping. |
| PAR-3 | Names are unique within a scope: bank parameters across the bank; event parameters across the owning event. An event parameter shadows a bank parameter of the same name within that event. |
| PAR-4 | Parameters exist at bank scope (one value for the bank) and event scope (one value per instance). A parameter is not owned by a layer, group or FX unit; it only *targets* one. |
| PAR-5 | Setting a parameter clamps to `[min, max]` and ignores non-finite values. An unknown name is a no-op plus a diagnostic; it must not throw or crash audio. |
| PAR-6 | `target` names `scope` (`bank` \| `event` \| `layer` \| `group` \| `fx`), the required owner IDs for that scope, and either `property` (a core property from §6.7) or `providerParam` (a provider-owned parameter). Exactly one of `property` and `providerParam` is present. |
| PAR-7 | At most one parameter may target a given `(scope, ownerId, property-or-providerParam)` binding. Two parameters driving the same binding is a validation error, not a last-writer-wins race. |
| PAR-8 | With no envelope, a parameter's value is applied directly. `property` targets use the property's unit and legal range; `providerParam` targets are normalized 0–1. A timeline envelope outputs values in the same unit or normalized range. |
| PAR-9 | Parameter application **replaces** the static authored value of the target property; it does not add to it. |
| PAR-10 | Value changes take effect within one audio block (≤ 10 ms at 48 kHz) and are smoothed over 5–20 ms to avoid zipper noise, except for `step` envelope curves, which are applied sample-adjacent. |
| PAR-11 | Parameter values persist for the lifetime of their scope: bank values until the bank unloads, event values until the instance stops. A new instance starts at `defaultValue`. |
| PAR-15 | `providerParam` is valid only for `scope` `fx` or `layer` and must name a parameter declared by the provider manifest that owns that FX processor or generator layer. The core validator cannot resolve provider manifests; a runtime reports an unknown provider parameter as unsupported. |
| PAR-16 | Provider parameters are normalized 0–1. A parameter targeting a `providerParam` must use `min` and `max` inside that range, and `defaultValue` must lie between them. The provider performs any mapping to its internal units. |

### 6.5 Envelopes (`ENV-*`)

| ID | Requirement |
| :--- | :--- |
| ENV-1 | An envelope has `enabled`, `domain` and at least one point. `domain` is `timeline_seconds` (x = elapsed seconds) or `timeline_normalized` (x = elapsed / `duration`, 0..1). Parameter-domain envelopes are not part of v1. |
| ENV-2 | Points must be strictly increasing in `x`. For `timeline_normalized`, `x` must lie inside 0..1; for `timeline_seconds`, `x` must be non-negative. Violations are validation errors. |
| ENV-3 | Interpolation uses the curve of the **left** point of the interval: `linear`, `step`, `smooth` (smoothstep, `3t²-2t³`) and `exp`. `exp` requires both endpoint values > 0 and falls back to `linear` with a warning otherwise. |
| ENV-4 | Timeline envelopes are evaluated against the instance's monotonic elapsed time, not against the wrapped playhead, so loops and backwards jumps do not rewind an envelope. The alternative — automation that repeats per segment pass — is Q5; if adopted it is an additive `scope` field, not a change to this rule. |
| ENV-5 | Outside the point range, the envelope holds the first or last value. A disabled envelope means "no automation"; the target keeps its authored value. |
| ENV-6 | An envelope's output is clamped to the target's legal range: the property range in §6.7 for `property` targets, or 0..1 for `providerParam` targets. The parameter's own `[min, max]` does not clamp the output. |

### 6.6 Events and parameters together

| ID | Requirement |
| :--- | :--- |
| PAR-12 | On a jump, the destination voice inherits the current bank and event parameter values. It does not reset to defaults. |
| PAR-13 | Envelope phase continuity across a jump is defined in Q4: elapsed time is inherited, so automation continues smoothly through the crossfade. |
| PAR-14 | Randomised per-voice gains and pitches apply *after* parameter-driven values, so automation and randomisation compose predictably. |

### 6.7 Property vocabulary (`PROP-*`)

The `property` field is not free text. This table is normative for v1 and is the single source for
validation and for runtime binding. Units and ranges in this table are semantic for core properties;
the `Parameter` object no longer carries a separate `unit` field. Provider-owned parameters are not
listed here: they are declared by the provider manifest and addressed with `providerParam` (PAR-15).

| Scope | Property | Unit | Legal range |
| :--- | :--- | :--- | :--- |
| `event` | `gainDb` | dB | −96 … +24 |
| `event` | `pan` | normalized | −1 … +1 |
| `event` | `pitchSemitones` | semitones | −48 … +48 |
| `layer` | `gainDb` | dB | −96 … +24 |
| `layer` | `pan` | normalized | −1 … +1 |
| `layer` | `pitchSemitones` | semitones | −48 … +48 |
| `layer` | `spawnRate` | spawns/second | 0 … 50 |
| `group` | `gainDb` | dB | −96 … +24 |
| `group` | `pan` | normalized | −1 … +1 |
| `bank` | `reverbSend` | normalized | 0 … 1 |
| `fx` (by type) | see §6.9 | — | — |

| ID | Requirement |
| :--- | :--- |
| PROP-1 | A `property` outside this table is a validation error, not a runtime surprise. |
| PROP-2 | Every scope requires the corresponding owner ID except `bank`: `layer` → `layerId`, `group` → `groupId`, `fx` → `groupId` (or the reserved master ID `master`) and `fxId`. |
| PROP-3 | Adding a property or FX type is a **minor** schema change; removing or retyping one is major. |
| PROP-4 | Provider parameters are not core properties. They are addressed with `providerParam`, validated against the provider manifest, and always normalized 0–1. |
| PROP-5 | Standard FX support is optional (FX-4, FX-7). A bank using a standard property declares a capability dependency; a runtime that does not implement that type reports it unsupported. |

### 6.8 Segments, loops and jumps (`SEG-*`, `JMP-*`)

Segments are named spans of a timeline event, used as controlled entry points for music and beds. The
bank declares the spans and which of them loop; the **host** decides when to move between them. There
are no automatic transitions in v1.0.0 — no `on_exit` rules, parameter conditions or priorities. That
design is preserved in Appendix A for v1.1.

The two ways of moving through a timeline sound different, by design:

- **Linear progression** crosses a segment boundary seamlessly, because layers are continuous on the
  event timeline and no voice restarts.
- **A jump** restarts the destination at its segment start, so the two voices are crossfaded.

```mermaid
flowchart LR
    S1["Intro<br/>0.0 - 8.0<br/>loop: false"]
    S2["Bed<br/>8.0 - 16.0<br/>loop: true"]
    S1 -->|"linear at 8.0 s"| S2
    S2 -->|"loop at 16.0 s"| S2
    S1 -.->|"host: gotoSegment(Bed)<br/>crossfade 0.5 s"| S2
    S2 -.->|"host: gotoSegment(Intro)<br/>crossfade 0.5 s"| S1
```

| ID | Requirement |
| :--- | :--- |
| SEG-1 | A segment has `id`, `name`, `start`, `end`, with `0 ≤ start < end ≤ duration`. Segments are half-open `[start, end)`. |
| SEG-2 | Segments within an event do not overlap and are listed in ascending `start` order. A gap between segments is legal and playable: the playhead continues through it, and `currentSegmentId` is null until the next segment starts. |
| SEG-3 | Segment `name` is authoring-facing; only `id` is referenced. Both are required. |
| SEG-4 | Segment bounds carry no audio behaviour. Linear progression is seamless because layers are continuous on the timeline; the fade that makes a jump inaudible is defined by JMP-2 and EVT-12, not by segment geometry. |
| SEG-5 | `segment.loop` (default false) makes the segment repeat. When the playhead reaches its end, it returns to its start sample-accurately, with no fade, so looping material must be authored seamlessly. Looping does not rewind the monotonic envelope clock (ENV-4). |
| SEG-6 | A non-looping segment passes linearly into the next segment when the playhead crosses its end; crossing is not a new voice and never crossfades. Reaching the end of the timeline stops the instance. |
| SEG-7 | Entering a segment by a jump evaluates layers at the destination segment's start: layers whose span contains that point begin partway into their source, layers that ended earlier are skipped, and later layers start when reached (LAY-3). |
| JMP-1 | The runtime exposes `gotoSegment(instanceId, segmentId, { crossfadeSec? })`. Any declared segment is a valid target; the bank does not restrict which jumps are musically allowed. |
| JMP-2 | A jump starts a destination voice at the destination segment's start and fades the source voice out over `crossfadeSec` using an equal-power law. Absent an override, `crossfadeSec` is the event's `defaultCrossfadeSec`. `crossfadeSec = 0` is a hard switch, still bounded by `edgeFadeSec` so it cannot click (EVT-12). |
| JMP-3 | A jump inherits the current bank and event parameter values and the instance's elapsed time; envelope phase continues through the crossfade (PAR-12, PAR-13). |
| JMP-4 | Jumps are host-driven: the bank declares no conditions, priorities, windows or automatic exits. Playback is deterministic for a given call schedule, parameter history, seed and block size (G3). |
| JMP-5 | Jumping to the currently active segment restarts it from its start. Jumping to any other segment begins at that segment's start, regardless of where the source playhead was. |
| JMP-6 | An unknown `segmentId` is a no-op with a diagnostic; it never stops the instance or corrupts playback. |

### 6.9 Groups and FX (`GRP-*`, `FX-*`)

| ID | Requirement |
| :--- | :--- |
| GRP-1 | An event may declare `groups`: ordered sub-mixes with `id`, `name`, `gainDb`, `pan` and an ordered `fx` array. Unrouted layers sum into the event master. |
| GRP-2 | The event itself has a master `fx` chain (an implicit group with the reserved ID `master`), so `fx`-scope parameters always have an owner (PROP-2). |
| GRP-3 | Signal flow per voice: layer source → layer gain/pan/pitch → group bus (sum of routed layers) → group FX chain → group gain/pan → master FX chain → event gain/pan → runtime output. |
| GRP-4 | Groups and their FX are per voice instance, so time-varying filter state belongs to the voice that owns it. A runtime may share state only when the chain has no parameter targets and no envelope automation. |
| GRP-5 | Group order is irrelevant to mixing; only `fx` array order is significant (index 0 processes first). |

```mermaid
flowchart LR
    L1["Layer<br/>groupId: body"] --> GB["Group bus: body"]
    L2["Layer<br/>groupId: body"] --> GB
    L3["Layer<br/>no groupId"] --> MB["Master bus"]
    GB --> BFX["body FX chain"] --> BGP["group gain / pan"] --> MB
    MB --> MFX["master FX chain"] --> EGP["event gain / pan"] --> OUT["Runtime output"]
```

| ID | Requirement |
| :--- | :--- |
| FX-1 | The v1 **standard FX vocabulary** is `gain`, `lowpass`, `highpass`, `bandpass`, `peaking`, `lowshelf`, `highshelf`, `compressor`, `delay`. These names and their parameters are standardized, but a runtime is not required to implement all of them. |
| FX-2 | Each processor has `id` (unique within the event), `type`, optional `bypass` (default false) and a `params` object restricted to the type's parameters. |
| FX-3 | Normative parameters per type: filters — `cutoffHz`, `q`, `gainDb` (shelves/peaking only); `gain` — `gainDb`; `compressor` — `thresholdDb`, `ratio`, `attackMs`, `releaseMs`, `kneeDb`; `delay` — `timeMs`, `feedback`, `mix`. |
| FX-4 | A runtime must declare which standard processor types it supports. A runtime may support **none**. An unsupported type is a load error in strict mode and a bypassed processor with a warning in lenient mode. Silent ignoring is forbidden. |
| FX-5 | Parameters targeting `fx` resolve to a specific processor instance and binding (`property` for standard FX, `providerParam` for extension FX); if the processor is bypassed or unsupported, the parameter write is a no-op with a diagnostic. |
| FX-6 | Reverb is not a processor type in v1. `reverbSend` (bank scope) is a runtime-provided send whose implementation is runtime-defined. |
| FX-7 | Standard FX are an **optional capability profile**. A zero-FX runtime is valid for the media/codec profile and links no standard-FX implementation. A bank that uses a standard type simply requires a target runtime that declares it. |
| FX-8 | Custom engine effects are provider-backed extension FX (EXP-33, PRV-1…PRV-3). Their public parameters are provider-owned, normalized 0–1, and addressed with `providerParam`; they never appear in the standard property vocabulary. |

### 6.10 Authoring, banks and export (`EXP-*`)

| ID | Requirement |
| :--- | :--- |
| EXP-1 | The extension offers: create bank, create action event, create timeline event, open inspector, validate and export. |
| EXP-2 | Creating an event inserts it inside the selected bank folder, inserts a track, moves the edit cursor to sample 0 and applies the event-type visual style (action = amber, timeline = teal) using both colour **and** an icon/text prefix, so colour is not the only signal. |
| EXP-3 | Bank and event identity are generated stable IDs stored in track extension state, never derived from names. Renaming a bank, track or item never changes an exported ID. |
| EXP-4 | REAPER regions map to segments; regions are the only source of segment times. A region's loop flag maps to `segment.loop`, and the inspector sets the start segment. v1.0.0 has no transition editor. |
| EXP-5 | The inspector writes the same canonical values the exporter emits; there is no second, hidden representation. Hand-edited metadata is validated on load and reported, not silently repaired. |
| EXP-6 | Export prompts for a destination root, then for each selected bank bounces every audio layer source and playlist variation and writes one bundle (BANK-1 … BANK-6) under `<destination>/<bank-slug>/`. Generator layers are written as runtime source descriptors and produce no audio asset (SRC-6). The audio format is selectable: WAV 48 kHz / 24-bit by default, or a compressed codec from BANK-10. |
| EXP-7 | Export is **all-or-nothing across the export set**: every selected bank is rendered and validated in staging, then all banks are swapped into place together. A failure in any bank leaves every previous bundle intact and reports which requirement failed. |
| EXP-8 | Export output is byte-identical for identical project state and settings, including audio, for every bank in the set. |
| EXP-9 | Within a bank, rendered file names are derived from stable slugs (`audio/<event>__<layer>__<variation>.<ext>`), collision-checked before rendering and case-insensitively unique (BANK-6). Bank slugs are unique across the destination. |
| EXP-10 | Identical source audio reached from multiple layers **within one bank** may be rendered once and referenced twice; the exporter reports per-bank size and duplicate savings. Bundles are self-contained, so cross-bank duplicates are rendered in each bank and reported as a set-level cost. |
| EXP-11 | FX on layer tracks, items and takes are **baked into the bounce**. Item/take volume, pan, pitch and item fade-in/out are baked too; only the layer track fader/pan become `layer.gainDb`/`layer.pan`. FX on event and group folder tracks are declarative bank FX: they are serialised into the manifest and bypassed while rendering, so an effect is never applied twice. A folder FX must resolve to a supported standard processor or a registered extension FX; otherwise export blocks with a named error. The export report lists both baked and bank FX. |
| EXP-12 | Export refuses to run when semantic validation fails, and lists every problem with track, region, marker and plain-language guidance. Structural problems must be fixable without reading JSON. |
| EXP-13 | Export never writes into a bank directory that contains a previous Sprout bundle unless the designer confirms replacement, and never deletes unrelated files in the destination. |
| EXP-14 | The export report records tool version, destination, audio format, per-bank event/layer/variation counts, voice budget, size, duplicate savings, every validation warning, and set totals across banks. This is the only place provenance is kept (BANK-3). |
| EXP-15 | The extension previews events. Preview is a **tool feature only**: it adds no fields to the bank and stores no state in it. The bank never describes how a preview should look or sound. |
| EXP-16 | Preview is delivered by the optional standalone **Sprout Player plugin**, which owns its own audio callback and loads a bundle or a preview session written by the extension. Export, validation and bank loading must never require the plugin to be installed or running. |
| EXP-17 | The preview engine must not introduce a second interpretation of the format. It exercises the same rules as export (segments, loops, jumps, layer timing, playlist selection) and can emit an observation log for debugging. Where preview and export disagree, the exported bundle is authoritative and the disagreement is a bug. |
| EXP-18 | Preview reproduces standard FX and custom effects through a versioned, hash-pinned provider registry: built-in standard implementations, registered stock/JSFX/Cabbage mappings, and native effect providers. The preview reports the provider, fidelity (exact, approximate or unsupported) and tolerances. Arbitrary VST/CLAP plugins are never loaded. A preview is not a substitute for conformance. |
| EXP-19 | Preview leaves no residue. It does not modify the authored project or the bank; the extension writes an atomic session file and the plugin opens it. Provider packages are loaded at plugin instantiation, not hot-reloaded. |
| EXP-20 | Authoring layout: a bank is a top-level folder; an event is a folder inside exactly one bank; groups are folders between the layer tracks and the event folder, mirroring `groupId`; layers are child tracks; playlist variations and scatter pool items are stacked lanes on their layer track (one item per lane). A scatter layer is identified by its `SPROUT_SCATTER_*` metadata; its span comes from the event or inspector. Generator layers carry a provider descriptor instead of an audio item. The exporter and preview both rely on this layout. |
| EXP-21 | Preview isolation is internal to the plugin engine; the REAPER project's mute, solo, transport, cursor and selection state are not modified. Tracks outside the selected event are simply not loaded. |
| EXP-22 | Playlist preview selects the active variation using the shared selection model — weights, cooldown and `avoidImmediateRepeat` — so what is heard matches what the bank will pick. Uniform random selection is not acceptable. |
| EXP-23 | Scatter preview realises a deterministic spawn schedule from the shared model and the current seed inside the plugin engine. Changing the seed or `spawnRate` re-realises. When the current parameter values schedule no spawns (for example `spawnRate` driven to 0), the layer is silent. |
| EXP-24 | Preview reports every approximation: a missing provider, an unsupported standard FX type, or a generator limitation such as action-only sources (SRC-2). It never silently substitutes different DSP. |
| EXP-25 | A project may contain one or more banks. A bank is a top-level folder; every event is a descendant of exactly one bank. An event outside any bank, or one that could belong to two, blocks export. |
| EXP-26 | Bank identity is a generated stable `bankId` plus a human name, stored on the bank folder. `bankId` is unique across the export set; event IDs remain unique within their bank. |
| EXP-27 | Bank-scoped parameters are authored on the bank folder/inspector and exported as that bundle's `parameters`. Event-scoped parameters are authored on the event and exported in that event's `parameters`. Different banks may expose different parameters; events inherit their own bank only. |
| EXP-28 | The destination layout is `<root>/<bank-slug>/` per bank, each with its own `bank.json` and `audio/`. Bank slugs derive from the bank name, are collision-checked and case-insensitively unique. |
| EXP-29 | The export set is atomic: every selected bank is staged and validated; if any fails, nothing is published and every existing bundle is untouched. On success, all banks are swapped together. |
| EXP-30 | Export defaults to all banks and may export a subset; unselected banks are left untouched. Cross-bank audio duplication is inherent to self-contained bundles and is reported per bank and for the set. |
| EXP-31 | FX role is determined by authoring location: layer-track, item and take FX shape the source and are baked; group-folder FX are `groups[].fx`; event-folder FX are `event.fx`. Bank FX are bypassed during bounce. FX on a bank folder have no v1 scope and block export. |
| EXP-32 | Bank FX are authored as standard processors or registered extension FX. A REAPER plugin on a folder is a preview representation, not the serialised contract. Export writes processor type and declared parameters; it never writes plugin paths, VST/CLAP identifiers, raw plugin state or the plugin's full parameter set. |
| EXP-33 | Custom engine FX live under `extensions.<vendor>.fx` on their owner. The bank stores a stable provider id and only the declared public parameter values. Provider descriptors are versioned, content-hashed and supplied by the adapter or project; adding one does not change the bank schema. Unlisted providers are never loaded. |
| EXP-34 | Event-scoped parameters targeting extension FX use `providerParam`; parameters targeting standard FX use `property`. Both are exported in the event's `parameters` array, and the target must resolve to a processor instance that exists in that event. |
| EXP-35 | Export may emit a sibling `requirements.json` listing the standard FX types and provider ids/versions/hashes the banks require. A target capability manifest can be selected to validate those requirements; without a selected target, export still succeeds and reports unresolved capabilities as warnings. Export never requires the preview plugin. |
| EXP-36 | Generator layers export their provider descriptor, parameter values and seed policy, never a library path or binary (SRC-6). A runtime without the provider reports the layer unsupported; export itself does not run the provider. |
| EXP-37 | Standard FX are an optional profile (FX-7). Export must not assume a target runtime implements any standard type, and a bank with no FX must export and load without a standard-FX or provider dependency. |
| EXP-38 | Bank FX are **runtime FX**: every standard or provider processor on an event/group must be targeted by at least one event-scoped parameter. A processor with no parameter target is an export warning (an error in strict mode): fixed processing belongs in layer/track/item FX and is baked. An explicit advanced “fixed engine FX” mode may exist later, but it must be visible in the editor and preview, never implicit. |
| EXP-39 | Runtime parameters are the primary authoring path for bank FX: adding a standard or provider processor prompts to expose at least one parameter. Fixed linear processing on layers can be baked with normal REAPER FX; fixed bus dynamics that must run after summing are the explicit exception and require a visible engine-FX choice. |
| EXP-40 | Variation groups are authored on a playlist layer with item-level `SPROUT_VARIATION_GROUP` labels plus layer-level `SPROUT_PLAYLIST_SELECTOR` and `SPROUT_PLAYLIST_DEFAULT_GROUP` metadata, exported directly into the playlist/item fields, and edited in the Variation Pool workspace page. The track also stores a lane-group map in `SPROUT_PLAYLIST_GROUPS` (`lane=group` records separated by `;`), used as a fallback when REAPER replaces an item with a new source and drops the item extension block, and the declared group labels in `SPROUT_PLAYLIST_GROUP_NAMES` (`;`-separated) so the workspace can list them once and assign them with dropdowns. |

### 6.11 Extension namespace (`EXT-*`)

| ID | Requirement |
| :--- | :--- |
| EXT-1 | The document may carry `extensions`: an object keyed by lowercase vendor slug (`csound`, `unity`, `web`), each holding an arbitrary JSON payload. |
| EXT-2 | Core runtimes must ignore unknown extension namespaces entirely and must not fail on their presence. |
| EXT-3 | No core behaviour may depend on an extension block. If a runtime needs a value to play correctly, it belongs in the core schema. |
| EXT-4 | Extension payloads may reference files (for example a bundled `.csd`) using the same relative-path rules as BANK-1; those files live under `extensions/<vendor>/`. |
| EXT-5 | An extension block may add parameters, but a parameter that changes *core* playback (variation choice, segment selection, layer timing) must be core, so that all runtimes agree. |

### 6.11.1 Providers and capabilities (`PRV-*`)

Providers are local runtime implementations of standard FX, custom effects or generator sources. They
are not bank content: the bank stores only stable provider ids and declared public values.

| ID | Requirement |
| :--- | :--- |
| PRV-1 | A provider package has a manifest declaring its stable `id`, kind (`effect` or `source`), version, ABI version, content hash, channel counts, and the public parameters it exposes (id, default and display label). The manifest and binary live outside the bank in a local provider registry. |
| PRV-2 | Provider public parameters are normalized 0–1 and are addressed from bank parameters with `providerParam` (PAR-15). The bank never stores provider paths, binary names, raw state or undeclared parameters. |
| PRV-3 | The registry is versioned and hash-pinned. A runtime loads only registered providers, verifies the content hash and ABI before use, and reports a missing, mismatched or unsupported provider as a diagnostic. A runtime may require reinstantiation to pick up a new provider; v1 does not require hot reload. |
| PRV-4 | Effect providers process planar float32 audio in blocks (`in` → `out`). Source providers create one instance per trigger with a deterministic seed, render blocks and report when finished. The provider `process` path must not allocate, lock or perform file I/O. |
| PRV-5 | A runtime publishes a capability manifest: codecs, the optional standard FX types it supports, and the provider ids it can load. The preview plugin and a game adapter publish the same shape. |
| PRV-6 | Compatibility is `bank requirements ⊆ target capabilities`. Preview is one optional target; export and bank loading must work when no preview is present. |
| PRV-7 | Native provider code is trusted local code in v1. It is never loaded from a bank, a network location or an arbitrary path. Arbitrary VST/CLAP plugins remain disallowed; a native provider is admitted only through the explicit provider registry. |
| PRV-8 | Generator sources are action-only, one-shot and non-seekable in v1 (SRC-2, SRC-6). Playlist/scatter generator items, seeking, looping and offline baking are deferred. |

### 6.12 Validation and conformance (`VAL-*`, `CON-*`)

| ID | Requirement |
| :--- | :--- |
| VAL-1 | Validation is two-stage: JSON Schema (draft 2020-12) structural validation, then semantic validation (referential integrity, ranges, uniqueness, segment geometry, envelope monotonicity, path and audio checks). |
| VAL-2 | Diagnostics identify a stable code, the JSON pointer of the offending value and a human-readable sentence. Designer-facing output avoids schema jargon and names the REAPER entity when the bundle came from an export. |
| VAL-3 | A command-line validator accepts a bundle path, prints all diagnostics (not just the first), and exits non-zero on error. Warnings do not fail the run unless `--strict-warnings` is given. |
| VAL-4 | The validator runs in CI on every fixture and is a mandatory gate in export (EXP-7). |
| VAL-5 | `bank.json` validates against the published schema with no network access: the schema is vendored in the repository and `$schema` is advisory (Q12). |
| VAL-6 | Validation inspects audio containers and codecs, not only presence (BANK-4, BANK-10 … BANK-13), including the gapless warning for lossy assets used in loops. |
| CON-1 | A conformance suite ships with the format: fixture bundles plus expected observations (segment and jump sequences, variation picks, parameter effects, error diagnostics). |
| CON-2 | Observations are compared as an ordered log of semantic events (segment entries, jumps, voice starts/stops, variation IDs, diagnostics), not as raw audio samples, so the suite is portable across runtimes and deterministic. |
| CON-3 | The reference runtime can emit that log in a headless mode, so adapter authors can run the same suite against their own engine. |
| CON-4 | Fixtures cover: action variation modes, cooldown, weighted selection, voice stealing, segment looping, linear progression, jump crossfades, edge fades, timeline envelopes, loop envelopes, group routing, standard FX parameter targeting, provider FX/parameter binding, generator sources, compressed and looped assets, and every validation error class. |
| CON-5 | Conformance has profiles: a **media profile** (codecs, layers, timing, playlists, scatter) that every runtime must pass; an optional **standard-FX profile**; and project-specific **provider profiles**. A zero-FX runtime can be conformant for the media profile without linking a standard-FX implementation. |
| CON-6 | Unsupported standard FX or providers are always diagnosed and never silently ignored. A provider profile passes only when the declared provider set, versions and hashes match the fixture requirements. |

### 6.13 Documentation (`DOC-*`)

| ID | Requirement |
| :--- | :--- |
| DOC-1 | A designer guide (no code) explains bank vs event vs layer, the two event types, variation modes and cooldowns, segments, loops and jumps, groups and FX, previewing an event, and a plain-English field cheat sheet. |
| DOC-2 | An implementer guide defines the playback contract with the same requirement IDs used here, plus a "minimum viable runtime" checklist and the codec/FX capability declaration. |
| DOC-3 | Every validation code is documented with cause, fix and a REAPER-side remediation where applicable. |
| DOC-4 | The docs state what a designer cannot do in v1 (§3), so the boundary is discoverable before a project depends on it. |

## 7. Non-functional requirements

| ID | Requirement |
| :--- | :--- |
| NFR-1 | Determinism: with a fixed seed, parameter schedule and trigger schedule, a conforming runtime produces an identical observation log on every run and across platforms. |
| NFR-2 | Audio-thread safety: no allocation, locking, file I/O or logging in the audio callback. Audio is preloaded and decoded before an instance starts. |
| NFR-3 | Load performance: a 5 MB `bank.json` validates and loads in under 200 ms on a mid-range laptop. Compressed assets decode lazily with a bounded cache; validation reads headers only, never full decodes. |
| NFR-4 | Playback performance: 64 simultaneous voices with 8 layered sources each on a 4-year-old laptop without dropouts, including compressed sources. |
| NFR-5 | Portability: validator and web runtime run on Windows, macOS and Linux on current Node and evergreen browsers. The REAPER front-end targets at least Windows and macOS. |
| NFR-6 | Failure behaviour: a malformed bank fails loudly at load with a diagnostic; it never plays a partially interpreted bank or produces silence without explanation. |
| NFR-7 | Privacy/offline: validation, export and playback require no network access. |
| NFR-8 | Observability: a debug mode can dump the active instance graph (voices, segments, parameters, FX states) and the observation log. |

## 8. Acceptance criteria

Written as Given/When/Then so each can become a fixture (CON-1). These are the definition of done for
v1; §9's phase table maps them to milestones.

**Bank format and validation**

- **AC-1** Given the showcase bank, when validated, then it passes structural and semantic validation
  and every referenced audio file resolves.
- **AC-2** Given a bank whose `startSegmentId` names no segment, when validated, then it fails with
  `SEG_UNKNOWN_START`, a JSON pointer to `startSegmentId`, and a message naming the missing id.
- **AC-3** Given a bank with two segments that overlap, when validated, then it fails with
  `SEG_OVERLAP` and names both segment IDs.
- **AC-4** Given a bank whose audio path escapes the bundle root, when validated, then it fails with
  `BANK_PATH_ESCAPE` and no file is read outside the bundle.
- **AC-5** Given a bank with an unknown top-level property, when validated in strict mode, then it
  fails; in lenient mode it passes with a warning; inside `extensions`, it always passes.
- **AC-6** Given a bundle exported twice from unchanged project state and settings, when compared, then
  every byte matches, including `bank.json` and all rendered audio.

**Audio assets**

- **AC-7** Given a bank that references Ogg Vorbis assets, when loaded by a conforming runtime, then it
  plays and the validator reports no codec diagnostics.
- **AC-8** Given a lossy asset used in a looping layer, when validated, then it warns
  `AUDIO_GAPLESS_UNSAFE` only if the container carries no trim information.
- **AC-9** Given a FLAC asset on a runtime that supports only WAV and Vorbis, when loaded in strict
  mode, then it fails with `AUDIO_UNSUPPORTED_CODEC` naming the file; in lenient mode that source is
  muted with the same diagnostic and the rest of the bank plays.
- **AC-10** Given a file whose bytes are Ogg Vorbis but whose extension is `.wav`, when validated, then
  it fails with `AUDIO_CONTAINER_MISMATCH`.

**Action events**

- **AC-11** Given an action event with a 4-item `shuffle` playlist and `avoidImmediateRepeat`, when
  triggered 12 times with a fixed seed, then each item appears 3 times, no item repeats
  consecutively, and the order is identical across runs and runtimes.
- **AC-12** Given `round_robin`, when triggered, then items appear in declared order and cycle.
- **AC-13** Given `gainRandomDb: 4`, when triggered 100 times, then every sampled attenuation lies in
  `[-4, 0]` and none exceeds the range.
- **AC-14** Given `maxVoices: 2` and `stealPolicy: oldest`, when triggered 3 times rapidly, then the
  first voice stops, 2 remain audible, and a voice-stolen observation is logged.
- **AC-15** Given `stealPolicy: reject` at the voice limit, when triggered, then the trigger returns a
  failure and the sounding voices are unchanged.
- **AC-16** Given `cooldownSec: 0.5` on a 3-item playlist, when triggered 10 times in 1 second, then no
  variation restarts before 0.5 s has elapsed since its own last start, and the log shows cooldown
  exclusion rather than a silent trigger.
- **AC-17** Given every item cooling down at once, when triggered, then the cooldown is ignored, a
  variation is chosen by the normal mode, and an observation notes the override.

**Scatter layers**

- **AC-41** Given a scatter layer with a fixed seed, when played twice, then spawn times, chosen items
  and pan/gain/pitch offsets are identical; with a different seed they differ.
- **AC-42** Given a scatter layer spanning 5.0–8.0 s, when a voice enters at 6.5 s, then no spawn
  occurs before 6.5 s, spawns continue to 8.0 s, and no spawn is heard past the event end.
- **AC-43** Given `maxConcurrent: 4` and a spawn rate that would exceed it, then concurrent spawns
  never exceed 4 and every skipped spawn is logged.
- **AC-44** Given a parameter targeting `layer.spawnRate`, when swept from 0 to 20, then the observed
  spawn count rises monotonically, and at 0 no spawn occurs.
- **AC-45** Given `panSpread: 0.5`, when 100 spawns are sampled, then every pan lies within
  [−0.5, +0.5].

**Timeline events**

- **AC-18** Given a timeline with `Intro` (0–8 s) and `Bed` (8–16 s), both `loop: false`, when played
  from `Intro`, then at 8 s the log records entry into `Bed` with no new voice and no crossfade.
- **AC-19** Given `Bed` with `loop: true`, when the playhead reaches 16 s, then it returns to 8 s within
  one block and the log records a loop.
- **AC-20** Given the final segment not looping, when the playhead reaches the end of the timeline, then
  the instance stops and logs completion rather than an error.
- **AC-21** Given a jump to `Bed` while in `Intro`, with `defaultCrossfadeSec: 0.5`, then the
  destination voice starts at `Bed`'s start, both voices are logged as sounding for 500 ms ± one audio
  block, and the source stops after the crossfade.
- **AC-22** Given a jump with `crossfadeSec: 0` between segments cut at a non-zero-crossing sample,
  then the edge fade keeps the rendered discontinuity below the click threshold.
- **AC-23** Given a jump to the currently active segment, then that segment restarts from its start.
- **AC-24** Given a jump into a segment whose start falls inside a long layer, then that layer starts
  partway into its source and layers that ended earlier are not started.
- **AC-25** Given a jump to an unknown segment id, then playback continues unchanged and a diagnostic
  is logged.

**Parameters, envelopes and FX**

- **AC-26** Given a parameter with no envelope targeting layer `gainDb` with `min -36`, `max 0`, when it is set to −18, then the target layer's gain is within ±0.5 dB of −18 dB and changes are smoothed (no discontinuity in the offline render).
- **AC-27** Given a `timeline_seconds` envelope spanning 0–12 s on a segment that loops 0–4 s, when
  the instance plays 20 s, then the envelope keeps advancing monotonically past 4 s instead of
  restarting, and reaches its last value (ENV-4).
- **AC-28** Given two parameters targeting the same `(scope, ownerId, property-or-providerParam)`, when validated, then it fails with `PAR_DUPLICATE_TARGET`.
- **AC-29** Given a parameter targeting `fx` `cutoffHz`, when its value is swept, then the rendered
  spectral centroid rises monotonically (proves the binding reaches real DSP).
- **AC-30** Given a layer routed to a group with a lowpass at 1 kHz, when compared with the same pack
  routed to master with the filter bypassed, then high-frequency energy is measurably lower.
- **AC-31** Given an unsupported FX type, when loaded in strict mode, then loading fails with
  `FX_UNSUPPORTED_TYPE` naming the type; in lenient mode it loads, bypasses and warns.
- **AC-58** Given an extension FX with a declared provider parameter and a bank parameter targeting it with `providerParam`, when previewed by a runtime that has the provider, then moving the parameter changes the provider's output; when the provider or parameter is missing, the mapping is reported unsupported and audio continues.
- **AC-59** Given an action event whose only layer is a generator source, when triggered twice with overlapping voices, then each trigger creates an independent provider instance, both render, and the same seed reproduces the same output; no game engine is involved.
- **AC-60** Given a bank with no FX and a runtime whose capability manifest declares no standard FX and no providers, when the bank is loaded, then it plays without errors and reports no missing FX capability.
- **AC-61** Given a single action event with one playlist layer containing `gravel`, `concrete` and `wood` variation groups and `selector: "surface"`, when triggered with `surface = "concrete"`, then only concrete items are eligible and all selection state is independent from the gravel and wood groups.
- **AC-62** Given a grouped playlist with `defaultGroup: "gravel"`, when triggered with an omitted or unknown selector value, then it falls back to gravel (or ungrouped items when no default group exists), logs `PLA_GROUP_FALLBACK` for an unknown value, and an ungrouped playlist keeps its original selection order.

**Authoring/export**

- **AC-32** Given a REAPER project with two events and one invalid segment, when export runs, then it
  fails, names the offending region and the fix, and no bank in the destination changes.
- **AC-33** Given a successful export, when each bundle is validated and loaded in the reference
  runtime, then both event types play, each variation in a playlist triggers, and the segment and jump
  sequence matches the expected observation log for the same parameter inputs and call schedule.
- **AC-34** Given a track rename after export, when exporting again, then event and layer IDs are
  unchanged and no downstream bindings break.
- **AC-35** Given a project where a track carries a REAPER compressor, when exported, then the audible
  result matches REAPER's bounce (FX baked) and the bank contains no duplicate compressor processor.
- **AC-36** Given an export to a directory containing unrelated files, when the designer declines to
  replace, then nothing is written or deleted and the error names the destination.

**Preview (plugin)**

- **AC-37** Given an action event, when previewed in the Sprout Player plugin, then its layers play once
  and the REAPER project's transport, mute, solo and selection state are unchanged.
- **AC-38** Given a timeline event with segments, when previewing and the designer jumps to another
  segment, then the plugin moves to that segment and logs the same jump the exported bank would
  produce.
- **AC-39** Given a standard FX type or provider the preview cannot reproduce, when previewing, then
  the preview reports that processor and still previews layers, timing and the parameters it can bind.
- **AC-40** Given a running preview, when it is stopped, then the REAPER project, cursor, selection and
  undo state are untouched and no temporary item or track remains.
- **AC-46** Given two events in a project, when previewing event B, then only event B's layers are loaded
  by the plugin; other event folders and non-event tracks (buses, returns) are neither muted nor
  modified.
- **AC-47** Given a playlist event with weights and a cooldown, when previewing 10 passes, then the
  audible variation on each pass equals the variation the shared selection model logs — not a uniform
  choice.
- **AC-48** Given a scatter layer, when previewing, then the realised spawns equal the runtime's spawn
  log for the same seed: same item, time, pan and gain.
- **AC-49** Given a scatter layer whose `spawnRate` is driven to 0 by a parameter, when previewing, then
  no spawn is realised and the layer is silent; raising the parameter again re-realises spawns without
  restarting the event's transport or phase.

**Multi-bank authoring/export**

- **AC-50** Given a project with `Core` and `Music` bank folders, when exporting all banks, then the
  destination contains `core/` and `music/`, each with its own `bank.json`, distinct `bankId`s and
  only the events nested under that bank.
- **AC-51** Given an event folder outside any bank, when export runs, then it fails with
  `EXP_EVENT_WITHOUT_BANK` naming the track, and nothing is published.
- **AC-52** Given two banks where one contains an invalid event, when exporting all banks, then the
  export fails and neither bank directory changes, including the valid one.
- **AC-53** Given different bank-scoped `reverbSend` defaults in `Core` and `Music`, when exported,
  then each bundle's `parameters` carries its own value and neither leaks into the other.
- **AC-54** Given a subset export of `Core`, when it completes, then the `Music` bundle on disk is
  unchanged and still loads.
- **AC-55** Given the same source audio used by an event in two banks, when exporting, then each
  bundle contains its own copy and the report lists the cross-bank duplication cost.

**FX authoring and preview providers**

- **AC-56** Given a low-pass on a group folder and a bake-only filter on a layer track, when
  exported, then the group low-pass is in `bank.json`, the layer filter is baked into the WAV, and
  the group low-pass is not.
- **AC-57** Given a registered custom FX on a group folder, when exported, then the manifest
  stores its provider id and declared parameter values only; when previewed, the plugin loads the
  listed provider and reports its fidelity.

## 9. Milestones

| Phase | Deliverable | Requirements satisfied |
| :--- | :--- | :--- |
| P0 | Decisions closed (§10), repository skeleton | — |
| P1 | `schema/audio-bank.schema.json` v2.1.0 + design decisions | BANK-*, EVT-*, LAY-*, PLA-*, SCT-*, PAR-*, ENV-*, PROP-*, GRP-*, FX-*, SEG-*, JMP-*, EXT-* |
| P2 | Semantic validator + CLI + documented codes | VAL-*, AC-1 … AC-10 |
| P3 | Web Audio reference runtime with observation log | EVT-9, JMP-4, CON-3, SCT-*, AC-11 … AC-31, AC-41 … AC-45 |
| P4 | Conformance fixtures + CI | CON-1 … CON-4, AC-6 |
| P5 | Designer and implementer documentation | DOC-*, NFR-1 … NFR-8 |
| P6 | REAPER front-end: authoring, multi-bank export and preview handoff | EXP-*, AC-32 … AC-40, AC-46 … AC-55 |
| P6b | Sprout Player plugin and provider host: FX, parameters, source providers | EXP-16 … EXP-24, PRV-*, SRC-* |
| P7 | CsoundUnity adapter (outside this spec's v1 gate) | G2 evidence |

## 10. Decisions

Blocking questions are closed. The register records the decisions; Q22's limitation is carried into the
preview report rather than left as an open issue.

### 10.1 Automation time base

`timeline_seconds` and `timeline_normalized` envelopes need a clock. A timeline event's playhead is
not monotonic: it loops within a segment, can jump backwards, and can land mid-segment. So "x = 4.0
seconds" is ambiguous, and the four coherent readings behave very differently:

| Option | What the designer hears | Suits |
| :--- | :--- | :--- |
| **A. Monotonic event clock** (current ENV-4) | A 12 s sweep keeps rising across 4 s loops; the third pass of a loop sounds brighter than the first. | One-off builds, evolving beds, `OverdriveTail`. |
| **B. Per-pass clock, normalised over the segment** | Every loop of a segment sounds identical; automation is periodic and `timeline_normalized` means 0..1 inside the *current segment*. | Driving loops, sirens, pulsing beds. |
| **C. Reset on entry at `targetOffset`** | Jumping into the middle of a segment starts automation at the matching point, so a loop's second half picks up where it left off. | Long musical sections. |
| **D. Absolute timeline position, ignoring jumps** | x always refers to the event's authored time; a jump backwards repeats automation. | Predictable sync to picture. |

**Decided:** v1.0.0 uses option A (monotonic elapsed time, ENV-4). No `scope` field ships in v1.0.0;
if option B is wanted later, `Envelope.scope: "event" | "segment"` is an additive v1.1 minor that
leaves existing banks unchanged. Options C and D are rejected: both make the same audio file sound
different depending on which jump brought the playhead there, which cannot be auditioned
predictably or explained to a designer.

### 10.2 Register

| # | Question | Decision | Status | Blocks |
| :--- | :--- | :--- | :--- | :--- |
| Q1 | `specify.md` vs the common `spec.md` naming. | Renamed to `spec.md`. | **Resolved** | — |
| Q2 | The runtime needs a defined start segment. | `event.startSegmentId` is required for timeline events. No preview/authoring state is stored in the bank. | **Resolved** | — |
| Q3 | Is the bank a directory or an archive? | Directory. Export prompts for a destination (EXP-6). Zip packaging is deferred (Q20). | **Resolved** | — |
| Q4 | Does the destination voice inherit elapsed time across a jump crossfade? | Inherit, so timeline envelopes continue smoothly (PAR-13, ENV-4). | **Resolved** | — |
| Q5 | Envelope time base under looping. | Option A in v1.0.0; option B as an additive v1.1 `scope` field (§10.1). | **Resolved** | — |
| Q6 | Are layer times relative to the event timeline or the current segment pass? | Absolute event-timeline positions (LAY-1, LAY-3). | **Resolved** | — |
| Q7 | `concurrent` playlists with unequal item lengths. | Each item plays to its natural end; `layer.duration` truncates all of them; validation warns when lengths differ by more than 50 ms. | **Resolved** | — |
| Q8 | Is a specific PRNG mandated for cross-runtime variation selection? | No. Runtimes accept a seed and must satisfy the statistical guarantees in AC-11/AC-13; seed fixtures are shipped per runtime. | **Resolved** | — |
| Q9 | Is Live Update (REAPER ↔ running game) in scope? | Deferred past v1; the extension namespace must not need a core change to support it later. | **Resolved** | — |
| Q10 | Does `reverbSend` require a runtime reverb? | Optional runtime capability; absence is a load-time warning, not an error. | **Resolved** | — |
| Q11 | Native C++ extension vs ReaScript + ReaImGui. | **Native C++ extension.** Audition must be audible inside REAPER, and ReaScript cannot touch the audio path. See §10.3. | **Resolved** | — |
| Q12 | Must `$schema` resolve over the network? | No. `$id` is advisory; the schema is vendored and validation is offline (VAL-5). | **Resolved** | — |
| Q13 | Project identity and licence. | Working name "Sprout"; MIT. | **Resolved** | — |
| Q14 | Optional `manifest.json` with sizes/hashes? | Not in v1. Sizes are reported by the export report (EXP-14); a manifest is additive later. | **Resolved** | — |
| Q15 | Is a parameter-driven `gainDb` absolute or relative? | Absolute replacement (PAR-9). A relative mode would need an explicit `mode` field. | **Resolved** | — |
| Q16 | Are segment gaps playable? | Yes. Playback continues through the gap and `currentSegmentId` is null until the next segment starts (SEG-2). | **Resolved** | — |
| Q17 | Which codecs are mandatory, and how are loop points protected from encoder padding? | WAV PCM and Ogg Vorbis mandatory; Opus, FLAC, MP3 optional; gapless metadata required for lossy loops (BANK-10, BANK-11). | **Resolved** | — |
| Q18 | Does each segment need its own fade in/out? | No. Jump crossfade, an event-level default and a click-safe edge fade cover boundaries; per-segment shaping uses a gain envelope. Segments carry no fade fields (SEG-4, SEG-5, EVT-11, EVT-12). | **Resolved** | — |
| Q19 | When every variation is cooling down, refuse or ignore? | Ignore the cooldown, play normally, log the override (PLA-9, AC-17). | **Resolved** | — |
| Q20 | Does zip bundle packaging ship? | Not in v1. Archive packaging and audio compression are separate features; audio compression is in v1, zip is deferred. | **Resolved** | — |
| Q21 | How does preview make sound inside REAPER, given that an extension cannot inject audio into the signal path? | **Superseded by Q28.** Preview moved out of the REAPER extension into the standalone Sprout Player plugin, which owns its audio callback. | **Resolved** | — |
| Q22 | Bank FX are not in REAPER's graph, so preview cannot render them exactly. What is acceptable? | **Superseded by Q28.** Preview resolves standard FX and custom effects through the provider registry and reports exact/approximate/unsupported. | **Resolved** | — |
| Q23 | Does scatter need FMOD-style 3D position randomisation? | **No.** 3D is out of v1; engines spatialise sounds natively, and the adapter attaches spatialisation per spawn (SCT-7). The bank carries no position data. | **Resolved** | — |
| Q24 | Is scatter a v1.0.0 layer mode or a v1.1 addition? | **v1.0.0.** A third layer variant reusing playlist items, selection state and parameters, and the case that forces preview to be more than linear playback. | **Resolved** | — |
| Q25 | When a parameter enables a scatter, does the spawn schedule restart, or only change density? | Only density. The schedule stays anchored to the layer's timeline start, so the phase is deterministic, re-enabling cannot fire a burst (missed intervals are dropped), and preview matches the runtime (SCT-8). | **Resolved** | — |
| Q26 | Should v1.0.0 include automatic transitions (on_exit/window triggers, parameter conditions, priorities)? | **No; deferred to v1.1** (Appendix A). Segments and loops stay; the host calls `gotoSegment`. This keeps the runtime and preview free of condition evaluation, latching and priority resolution. | **Resolved** | — |
| Q27 | How are multiple banks authored and exported from one project? | Banks are top-level folders; an event belongs to exactly one bank; bank parameters live on the bank folder; export writes one bundle per bank under `<root>/<slug>/` and is atomic across the set; subset export is allowed. | **Resolved** | — |
| Q28 | How does preview reproduce engine-specific DSP without making the bank engine-specific? | The bank stores only stable provider ids and declared public values. Preview and the game adapter load the same versioned, hash-pinned provider packages. Preview is optional; capabilities are compared explicitly through a requirements file and capability manifests (PRV-1…PRV-8). | **Resolved** | — |
| Q29 | Are standard FX mandatory for every engine? | No. Standard FX are an optional capability profile; a runtime may support none. A bank using a standard type requires a target runtime that declares it, and unsupported types are diagnosed (FX-4, FX-7, CON-5). | **Resolved** | — |
| Q30 | Where did parameter units and parameter-domain envelopes go? | Removed in v1. A parameter is `min`/`max`/`defaultValue` only. Core-property targets use the property's unit; provider parameters are normalized 0–1. Envelopes automate over time only (PAR-1, PAR-8, ENV-1). | **Resolved** | — |

### 10.3 Q11 — the front-end is a native C++ extension

**Decision:** the REAPER front-end is a native extension, not ReaScript.

The reason is audition. A designer has to hear an event before trusting it, and ReaScript cannot reach
the audio path: it can move the cursor, fire transport actions, create items and draw UI, but it cannot
run DSP or feed samples into REAPER's graph. Audition remains a v1 tool feature (EXP-15 … EXP-24), so
the front-end must be native even though playback itself lives in the separate preview plugin.

**Audition does not go in the schema**, and this is a deliberate boundary:

- Preview is derived state. It is a function of the bank (or project) plus a transport position and a
  set of parameter values — all of which already exist as core fields. A `preview` block would add
  nothing a tool cannot compute, and would force every runtime to parse and ignore it (EXP-15).
- What the schema owes preview is *information*, not instructions: segments, loops, jumps, layer
  timing, parameter targets, envelope domains and scatter spawn rules are exactly what a preview needs
  to evaluate. That is why the core model had to be precise in the first place.
- Preview capability is not uniform, which is another reason it cannot live in the format. It depends
  on the event's shape, not on the bank.

### 10.4 Q28 — preview is the standalone plugin with provider parity

Preview is a **separate, optional runtime** (the Sprout Player plugin), not REAPER's transport and not
a required part of export. The bank remains engine-agnostic; provider packages are the seam that lets
preview and a game engine run the same DSP.

- **Standard FX are optional.** The plugin may implement some, all or none of the standardized types.
  A bank that uses one requires a preview/game capability that declares it.
- **Custom effects and generator sources are providers.** The bank stores a stable provider id and
  declared public values only. The provider manifest carries the ABI, version, hash, channels and
  public parameter list. The plugin and the game adapter load the same package.
- **Preview is not a gate unless a project opts in.** Export and validation work without the plugin.
  A project may validate a bank against the preview registry, a game capability manifest, both or
  neither. Compatibility is `bank requirements ⊆ target capabilities`.
- **No hot reload.** New providers require plugin reinstantiation. The extension may rescan provider
  manifests when an authoring dialog opens; the audio host does not load libraries on the audio thread.
- **Generator sources are action-only in v1.** One provider instance per trigger, deterministic seed,
  no seeking, no looping and no offline baking. Playlist/scatter generator items are deferred.
- **Trusted native code in v1.** Providers are local, hash-pinned and never loaded from the bank or a
  network path. Arbitrary VST/CLAP plugins remain disallowed.

**Approximations reported by preview** (EXP-24): a missing provider or provider parameter, an
unsupported standard FX type, and any generator limitation. Preview never substitutes different DSP
silently. A standard-FX provider may be exact or approximate; the report names the fidelity and
tolerance.

The authoring layout (EXP-20) still exists: one event per folder, layers as child tracks, groups as
folders, and playlist/scatter content visible in the project. It gives the extension enough structure
to write a preview session and the exporter enough structure to serialize the bank. It no longer
depends on REAPER's transport to conduct playback.

**Build implications**

- CMake project against the REAPER SDK; MSVC on Windows, Clang/Xcode on macOS.
- SWELL for UI (no ReaPack or ReaImGui dependency for designers), or ReaImGui bundled if UI velocity
  matters more than dependency-free installation — decide in P6 (plan §12 T5).
- Code signing and notarisation, so the download is not blocked by the OS.
- Platforms: Windows x64 and macOS universal first; Linux optional.
- The preview model and the exporter share one C++ model and are exercised by the conformance fixtures
  through a process-level adapter (plan §7.1), so preview cannot drift from the format.

**What does not change:** the schema, the validator and the Web Audio reference runtime. They remain
the specification; the extension consumes them.

## 11. Scope guard

Anything not listed in §6 is out of scope for v1, including features that appear desirable during
implementation. Adding one requires a requirement ID, an acceptance criterion and a schema design
decision — in that order.

## 12. Appendix A — Deferred: automatic transitions (v1.1)

v1.0.0 moves between segments only when the host asks. The original design allowed the bank to decide,
and that design is preserved here so v1.1 is additive rather than a redesign.

An automatic transition would be a document-level object with:

| Field | Meaning |
| :--- | :--- |
| `fromSegmentId`, `toSegmentId` | The edge. Equal ids mean a loop. |
| `trigger` | `on_exit` (evaluate when the playhead reaches `fromSegment.end`) or `within_window` (evaluate every block inside `[startOffset, endOffset]` relative to the segment start). |
| `window` | Required for `within_window`; start and end offsets inside the source segment. |
| `condition` | `{ parameter, op, value }` compared against a numeric parameter. Omit for an unconditional fallback. |
| `priority` | Higher wins; ties break by ascending `id` so behaviour is deterministic. |
| `crossfadeSec` | Overlap between source and destination voices; defaults to the event's `defaultCrossfadeSec`. |
| `targetOffset` | Entry offset inside the destination segment. |

Why it was deferred:

- It needs a latching, priority-resolved evaluator plus a "no eligible exit" policy, which is the
  densest part of a runtime to specify, test and preview.
- It interacts with every timing decision already in v1.0.0 (monotonic envelopes, layer entry, scatter
  phase), so mistakes there would be expensive to unwind.
- Host-driven jumps cover the common case, and many teams prefer to own the musical state machine.

Migration is additive: `segments`, `startSegmentId` and `Segment.loop` stay as they are, and a v1.0.0
bank is a valid v1.1 bank with no automatic edges. New fields are optional, and v1.1 runtimes remain
backwards-compatible with v1.0.0 documents.

Outstanding questions to carry into v1.1: window bound inclusivity; whether a transition may fire more
than once per pass; and whether `segment.loop` remains the loop mechanism or is expressed as a
self-edge (it should remain — loop is simpler and sample-accurate).
