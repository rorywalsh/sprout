# Sprout — Technical Plan

**Implementation plan for format v2.1.0** — companion to [spec.md](./spec.md)

This plan answers *how*. Requirement IDs refer to `spec.md`; decisions are numbered `D1…` and are
referenced from `tasks.md`.

---

## 1. Starting point and constraints

| Constraint | Source |
| :--- | :--- |
| Schema, validator and a reference runtime come before the REAPER front-end. | Decisions D1, D2 |
| The reference runtime in v1 is a small Web Audio player, used as a test bed. | Decision D2 |
| Groups and group-scoped FX are part of v1.0.0, not a later minor. | Decision D3 |
| The exporter bounces audio into the bundle; the bank is self-contained. | Decision D4 |
| Compressed audio (Ogg Vorbis required, Opus/FLAC/MP3 optional) is supported in v1. | Decision D10 |
| Bundles are directories; export prompts for a destination. Zip packaging is deferred. | Decision D12 |
| The REAPER front-end is a **native C++ extension**, because audition must be audible inside REAPER. | Decision D7 |
| Preview is a tool feature: it adds nothing to the bank and is not part of the format. | Decision D11 |
| Preview was **REAPER conducted** (D14); superseded by the Sprout Player plugin, which owns playback in its own audio callback. | Decision D14 |
| Scatter is a core layer mode in v1.0.0 (Q24 pending confirmation). | Decision D13 |
| The project is MIT-licensed. | Q13 |
| Nothing has shipped, so there is no backwards-compatibility obligation. | — |

## 2. Decision log

| # | Decision | Rationale | Reversible? |
| :--- | :--- | :--- | :--- |
| D1 | **Schema-first.** The JSON Schema plus a conformance suite is the product; tools are consumers. | The format is the contract every other component compiles against. Building the exporter first would bake REAPER assumptions into the wire format, which is exactly what G2 forbids. | Hard (format migrations) |
| D2 | **Web Audio player as the v1 reference runtime.** | Immediately runnable, no Unity/Csound toolchain in the loop, fast iteration on ambiguous behaviour (crossfades, segment jumps). It proves the format is not Unity-shaped. CsoundUnity is a phase-7 adapter against the same fixtures. | Easy |
| D3 | **Groups and event master FX in v1.0.0.** | `scope: fx` parameters need an owning chain, and group routing needs a layer→bus field. Shipping without them would create a known-broken shape. | Hard |
| D4 | **Exporter bounces audio.** | Self-contained, reproducible bundles; removes a whole class of "works on my machine" path drift. | Medium |
| D5 | **TypeScript monorepo** for schema tooling, validator and web player; Lua for the REAPER front-end. | One toolchain for validation + playback means the schema, validator and reference runtime share types and run in one CI pipeline. Ajv gives draft 2020-12 with useful error paths. | Medium |
| D6 | **Observations, not sample comparisons**, for conformance. | Sample-exact audio is not portable across browsers/engines. A semantic event log is deterministic, readable in a diff, and testable in Node without an audio device. | Easy |
| D7 | **Native C++ REAPER extension** (SDK + SWELL), not ReaScript. | Q11. Audition is a v1 requirement and ReaScript cannot reach the audio path, so the front-end must be able to drive its own preview. Cost: a CMake build matrix, code signing and notarisation. | Hard (rewrite later) |
| D8 | **Strict validation by default, lenient opt-in.** | Designers should hit errors at export, not in a game build. Lenient mode exists for adapter debugging. | Easy |
| D9 | **`extensions` for all engine-specific data**; the core schema stays neutral. | G2. Includes Csound `.csd` payloads and channel-name mappings. | Hard |
| D10 | **Compressed audio in v1:** WAV PCM + Ogg Vorbis required, Opus/FLAC/MP3 optional, declared as a runtime capability. | Codec support is the difference between a 40 MB and a 4 MB bank, and Web Audio decodes all of these natively. Capability declaration keeps adapters honest instead of silently muting. | Easy (adds a field) |
| D11 | **Preview is a tool feature, never a schema feature.** The standalone Sprout Player plugin loads the bank and registered provider packages; the bank stores no preview state. | Derived state needs no fields: the bank already carries segments, loops, jumps, layer timing, targets and envelope domains, which is exactly what a preview evaluates. Anything stored would force every runtime to parse and ignore it (EXP-15). | Medium |
| D12 | **Bundles are directories, chosen at export time.** | Simplest reproducible artefact; native path semantics; no zip library in the exporter. Zip packaging is additive (Q20). | Easy |
| D13 | **Scatter is a third layer variant** (audio, playlist, scatter) in v1.0.0. | Playlists cover per-trigger choice; scatter covers generative beds (rain, crickets, chatter). It reuses `PlaylistItem`, selection state and parameter targeting, so it is a variant rather than a subsystem — and it is the case that proves preview cannot be linear playback. | Medium |
| D14 | **Superseded by D18/D20:** preview was REAPER conducted (conduct → realise → render). It is now the standalone Sprout Player plugin with provider-backed parity. | The extension cannot own a reliable real-time audio callback; the plugin can, and providers let preview match a game engine's DSP. | Easy |
| D15 | **Segments are host-driven; no automatic transitions in v1.0.0.** The bank declares segments and `loop`; the host calls `gotoSegment`. | Q26. Removes condition evaluation, windows, latching and priority resolution from the runtime, preview and fixtures, while keeping music sections and stingers. Automatic transitions are additive in v1.1 (spec Appendix A). | Easy |
| D16 | **One project, many banks.** Banks are top-level folders; an event belongs to exactly one bank; export writes one bundle per bank under `<root>/<slug>/`, atomically across the set. | Q27. Matches the real workflow — one project per game title — and keeps the bank as a load group without forcing multiple projects. The schema is unchanged: a bank is still one bundle. | Hard (P6 structure) |
| D17 | **Standard FX are an optional capability profile.** The type names and parameters remain standardized, but a runtime may support none, some or all. | Forces no compressor/filter implementation on bespoke engines. A bank using a standard type declares a capability dependency; unsupported types are diagnosed (FX-4, FX-7). | Medium |
| D18 | **Native provider SDK for effects and generator sources.** C ABI, manifest, content hash, local registry, trusted in v1, no hot reload. | Gives preview/game parity for engine-specific DSP without putting code or paths in the bank. Source providers are action-only one-shots in v1 (SRC-2, SRC-6, PRV-1…PRV-8). | Medium |
| D19 | **Runtime parameters are simple scalars.** No `unit` field and no parameter-domain envelopes. Core-property targets use the property's unit; provider parameters are normalized 0–1 and addressed with `providerParam`. No host automation registration. | Keeps the game-facing contract small and avoids dynamic host parameter lists. Providers own their 0–1 interpretation, which is where engine parity comes from. | Easy |
| D20 | **Preview is optional; capabilities are explicit.** Export and bank loading do not require the preview plugin. A bank's requirements are compared to a chosen target capability manifest; preview is one optional target. | A designer can bypass preview, and a bespoke game engine can declare zero standard FX/providers. The bank stays engine-agnostic; playability is capability-relative (PRV-5, PRV-6, EXP-35). | Medium |
| D21 | **Bank FX are runtime FX.** Fixed processing uses REAPER layer/track/item FX and is baked. Every standard/provider event/group FX must be targeted by at least one runtime parameter; an unreferenced bank FX is an export warning. | Removes the invisible fixed-FX middle state. Linear fixed filters bake equivalently per layer; fixed bus dynamics are the explicit advanced exception (EXP-38, EXP-39, T116). | Medium |
| D22 | **Shared web UI and branded extension workspace.** Extract the preview HTML/CSS/JS into a shared package and host it with `choc::ui::WebView` in a modeless extension window, using the same design tokens as the plugin. | The plugin already uses choc (WebView2/WKWebView). Sharing the UI layer gives consistent branding and avoids implementing every editor twice in SWELL. Native menus remain as shortcuts (T113–T115). | Medium |

## 3. Repository layout

```
sprout/
├─ spec.md                     # what / why (normative)
├─ plan.md                     # how
├─ tasks.md                    # work breakdown
├─ LICENSE                     # MIT
├─ README.md
├─ docs/
│  ├─ designer-guide.md        # DOC-1
│  ├─ implementer-guide.md     # DOC-2
│  └─ validation-codes.md      # DOC-3
├─ schema/
│  ├─ audio-bank.schema.json   # canonical, hand-maintained contract
│  ├─ provider.schema.json     # native provider package manifest
│  ├─ capabilities.schema.json # runtime/preview capability manifest
│  ├─ properties.json          # PROP-* vocabulary, shared by validator + docs
│  └─ examples/                # small valid banks, providers and capabilities
├─ packages/
│  ├─ core/                    # shared TS types, diagnostics, bank loading, path rules
│  ├─ validator/               # ajv wrapper + semantic rules + CLI
│  └─ player/                  # Web Audio reference runtime + headless observation log
├─ sdk/                        # native provider SDK (C ABI, C++ helper, examples)
│  ├─ include/sprout/          # provider.h and provider.hpp
│  ├─ examples/                # gain, multi-filter and procedural source
│  └─ tests/                   # host harness (lifecycle, ABI, determinism)
├─ ui/                         # shared Sprout web UI and workspace assets
├─ preview/                    # Sprout Player plugin (Lattice CLAP/VST3/AU)
├─ conformance/
│  ├─ fixtures/<case>/         # bank.json + audio/* + script.json + expected.json
│  └─ runner/                  # executes fixtures against any adapter via a narrow interface
├─ tools/
│  └─ make-fixtures/           # synthesises deterministic test audio (WAV, Vorbis, Opus)
└─ reaper-ext/                 # Phase 6: native C++ extension (REAPER SDK + SWELL)
   ├─ CMakeLists.txt
   ├─ src/
   │  ├─ model/                # one C++ bank model shared by export and preview
   │  ├─ authoring/            # tracks, regions, metadata, inspector
   │  ├─ preview/              # conduct, realise and render modes
   │  └─ export/               # render, validate, atomic swap
   └─ protocol/                # JSON-lines adapter for conformance fixtures
```

Rationale for `conformance/fixtures` living outside `packages/`: adapter authors for CsoundUnity,
Godot or Unreal consume the fixtures without installing the TypeScript workspace.

## 4. Schema design decisions

The schema is authored from scratch against `spec.md`; these are the choices where a naive reading of
the requirements would produce an ambiguous or unvalidatable shape.

| # | Decision | Why | Requirement |
| :--- | :--- | :--- | :--- |
| SD-1 | `event.startSegmentId` is required for timeline events; there is no preview/authoring block. | Without it a runtime has no defined start point. Preview state is explicitly excluded from the bank. | EVT-3, EXP-15 |
| SD-2 | Add `event.groups[]` and an event master `fx[]` (reserved group ID `master`). | `scope: fx` parameters need an owning chain. | GRP-1, GRP-2 |
| SD-3 | Add `layer.groupId`. | Nothing else routes a layer into a group. | LAY-6 |
| SD-4 | Target FX by `groupId` + `fxId`; replace the free-form `property` string with a `$defs/PropertyRef` enum sourced from `properties.json`. | Name-based lookup cannot be validated, and two processors of the same type are indistinguishable. | PROP-1…PROP-3, FX-5 |
| SD-5 | Add `extensions` at document, event, layer and FX level. | Engine payloads (`.csd`, Unity hints) without core leakage. | EXT-1…EXT-5 |
| SD-6 | Constrain `Parameter.name` with a pattern; require uniqueness per scope. | Needed for Csound channel and JS property addressing; makes shadowing rules checkable. | PAR-2, PAR-3 |
| SD-7 | `fx.type` enum plus per-type `params` in `properties.json`. | FX-1…FX-3; one source for validation, runtime binding and docs. | FX-1…FX-3 |
| SD-8 | Document `reverbSend` as a runtime capability, not a processor type. | Avoids inventing a mixer or a reverb implementation in v1. | FX-6, Q10 |
| SD-9 | Define the curve of an envelope point as belonging to the **left** point, with explicit maths for `smooth` and `exp`. | Two runtimes would otherwise interpolate differently. | ENV-3 |
| SD-10 | No `generatedBy`, timestamps or tool version in the bank. | Reproducibility (G4): a bank must be byte-identical across exports. Provenance lives in the export report. | BANK-3, EXP-8, EXP-14 |
| SD-11 | `additionalProperties: false` throughout, with `$comment` on anything intentionally open (extensions). | Strict validation with useful pointers. | BANK-7 |
| SD-12 | `$id` is `.../v2/audio-bank.schema.json`, vendored in the repo; `$schema` is advisory. | Offline validation in CI and in the exporter. | VAL-5 |
| SD-13 | Event retrigger cooldown: `event.cooldownSec` rejects new action instances inside the window. Variation pools have no cooldown. | Cooldown is a retrigger policy, not a variation-selection rule. It matches FMOD's event cooldown and keeps the pool semantics simple. | EVT-13 |
| SD-14 | Add `event.defaultCrossfadeSec` and `event.edgeFadeSec`. | Jumps inherit a sensible crossfade without repeating it; the edge fade guarantees no click on hard switches, truncations and stops. | EVT-11, EVT-12, JMP-2 |
| SD-15 | Audio stays a plain relative path; codec is inferred from the container, and support is a runtime capability, not a schema field. | Keeps the schema neutral and lets a bundle mix codecs. The validator, not the schema, enforces BANK-10…BANK-13. | BANK-4, BANK-10…BANK-13 |
| SD-16 | `Layer` becomes a three-way `oneOf`: `audio`, `playlist`, `scatter`; scatter requires `startTime` + `duration` and reuses `PlaylistItem`. | One variant instead of a parallel "instrument" concept; the pool and weights are already defined; scatter has its own cooldown. | SCT-1…SCT-8, LAY-2 |
| SD-17 | Add `layer.spawnRate` to the property vocabulary. | Scatter density must be drivable by a game parameter without timeline edits (SCT-8), and the property table is the only place targets are legal. | PROP-1, SCT-8 |
| SD-18 | Fix the authoring layout: event = folder, groups = nested folders, layers = child tracks, playlist variations and scatter pool items = stacked lanes. Scatter is distinguished by `SPROUT_SCATTER_*` metadata rather than lane position. | Preview's conduct mode depends on unambiguous event membership and one-item-per-lane; export reads the same structure. | EXP-20 … EXP-24 |
| SD-19 | `Segment.loop` replaces the self-transition loop; `Transition` and `Condition` do not exist in v1.0.0. | A loop is a property of a span, not an edge: sample-accurate and needing no evaluation. Automatic transitions are deferred (spec Appendix A) and re-added additively. | SEG-5, Q26 |
| SD-20 | Retrigger suppression is an explicit event-level cooldown, not variation cooldown and not an implicit host rule. | The designer can suppress spam without hiding intentional overlaps, and the runtime reports a rejected trigger instead of silently changing which variation plays. The game may still suppress calls before `trigger`. | EVT-13 |
| SD-21 | FX role follows authoring location: event/group folder FX are bank FX; layer/item/take FX are baked. | One unambiguous boundary. Folder FX map directly to the bank's event and group chains, while source FX belong to the rendered asset. Bypassing folder FX during bounce prevents double-processing and preserves the GRP-3 signal order. | EXP-11, EXP-31, AC-56 |
| SD-22 | Bank FX use canonical processors or registered extension FX; preview providers come from a versioned, hash-pinned registry. | The bank must not contain plugin paths or opaque state. A registry lets stock/JSFX/Cabbage approximate an engine without changing the format; declared public parameters are the only serialised plugin values. | EXP-18, EXP-32, EXP-33, AC-57 |
| SD-23 | Named variation groups: optional `playlist.selector` (trigger argument name), `playlist.defaultGroup` and `playlist.items[].group`; trigger arguments choose a group at trigger time instead of adding events or numeric parameters. | A single footstep event keeps one pool per surface; the selector snapshots per trigger, state is per group, and existing ungrouped playlists are unchanged. Trigger arguments avoid brittle numeric group indices. | PLA-8…PLA-11, EVT-9, AC-61, AC-62 |

**Schema authoring rules**

- `$defs` order mirrors the document order; `required` before `properties`.
- Every `description` is one sentence in designer language, not "the id of the thing".
- Every numeric field states its unit in the description (`seconds`, `dB`, `Hz`).
- `examples` live in `schema/examples/`, not inline, so the schema stays readable.
- The schema is validated by a meta-schema check in CI (`ajv compile` + a self-test).

## 5. Validator architecture

Two stages, one diagnostic type.

```mermaid
flowchart TD
    P["bundle path"] --> B["bundle.ts<br/>resolve bank.json, normalise paths<br/>BANK-1 … BANK-6"]
    B --> S["structural.ts<br/>ajv 2020-12, all errors<br/>BANK-7, BANK-8"]
    S --> M["semantic rules<br/>ids, segments, loops, jumps,<br/>envelopes, references, audio"]
    M --> D["diagnose()<br/>code, severity, pointer, message, hint"]
    D --> O["human report / --json"]
```

| Rule family | Module | Requirements |
| :--- | :--- | :--- |
| Bundle resolution, path safety | `bundle.ts` | BANK-1, BANK-6 |
| Selector/uniqueness/shadowing | `semantic/ids.ts` | BANK-9, PAR-2, PAR-3, PROP-2 |
| Segment geometry, loops, gaps, jump targets | `semantic/segments.ts` | SEG-1…SEG-7, JMP-6, Q16 |
| Envelope domains and monotonicity | `semantic/envelopes.ts` | ENV-1…ENV-3, PAR-7 |
| Cross-references (layer→group, param→owner, FX ids, weights) | `semantic/references.ts` | LAY-6, PLA-7, FX-5 |
| Audio containers, codecs, gapless | `semantic/audio.ts` | BANK-4, BANK-5, BANK-10…BANK-13 |

Design notes:

- **Nothing stops at the first error.** Ajv runs once over the document; semantic rules only run on
  the parts that structurally validated, so one typo does not hide ten other problems.
- **Codes are stable and documented** (`VAL-2`, `DOC-3`): `SEG_OVERLAP`, `SEG_UNKNOWN_START`,
  `PAR_DUPLICATE_TARGET`, `BANK_PATH_ESCAPE`, `FX_UNSUPPORTED_TYPE`, `AUDIO_UNSUPPORTED_CODEC`,
  `AUDIO_GAPLESS_UNSAFE`, `AUDIO_CONTAINER_MISMATCH`, …
- **Diagnostics carry a `hint`** aimed at designers: what to do in REAPER. The validator does not know
  about REAPER; the exporter maps codes to REAPER entities (EXP-12). One mapping table, one source.
- **Audio probing** reads container headers only (WAV `fmt `, Ogg identification header, FLAC
  STREAMINFO, MP3 frame header), never full decodes, so validating a large bundle is fast (NFR-3).
- **Gapless check** (BANK-11): for a lossy file used in a looping layer, look for Opus pre-skip /
  end-trim or Vorbis granule-position trim. Missing metadata is a warning, not an error, because some
  codecs cannot express it (MP3).
- **`--json` output** for CI and for the exporter's own gate; human output is grouped by file and
  severity, with a final count.
- The validator is published as a CLI and an importable function; the exporter shells out to it (or
  calls the bundled version) so there is exactly one rule implementation (`VAL-4`).

## 6. Reference runtime (Web Audio)

### 6.1 Module map

| Module | Responsibility | Requirements |
| :--- | :--- | :--- |
| `bank/load.ts` | Fetch + validate + resolve paths; reject on error. | BANK-5, NFR-6 |
| `bank/model.ts` | Immutable loaded model, indices by id/name. | BANK-9 |
| `audio/buffers.ts` | Decode + cache `AudioBuffer`s, bounded LRU, mono/stereo, mixed codecs. | BANK-10…BANK-12, NFR-2, NFR-3 |
| `graph/voice.ts` | Builds a voice graph: sources → layer gains → group buses → group FX → master FX → event gain/pan → out. | GRP-3, FX-1 |
| `graph/fx.ts` | Maps processor types to Web Audio nodes; single place with the support table. | FX-1…FX-4 |
| `graph/params.ts` | Parameter table, smoothing via `setTargetAtTime`, envelope evaluation. | PAR-8…PAR-10, ENV-1…ENV-6 |
| `playlist/select.ts` | Weighted random / shuffle / round-robin cursors and seeded PRNG; scatter item cooldown windows. | PLA-1…PLA-7, SCT-9 |
| `playlist/scatter.ts` | Spawn schedule from rate + jitter, per-spawn item/pan/gain/pitch draws, concurrency cap, tail trimming. | SCT-1…SCT-8 |
| `timeline/transport.ts` | Segment playhead, linear progression, loop seek, jump crossfade, edge fades. | SEG-*, JMP-*, EVT-10…EVT-12 |
| `runtime.ts` | Public API: trigger, start, stop, setParameter, query, capabilities, debug dump. | EVT-9, NFR-8 |
| `observe.ts` | Emits the semantic log used by conformance. | CON-2 |
| `headless.ts` | Runs a fixture with a scripted parameter/trigger schedule on a virtual clock. | CON-3 |

### 6.2 Scheduling model

All timing derives from `AudioContext.currentTime` in **seconds**, converted to sample positions only
inside the transport.

- A lookahead scheduler runs every 25 ms from a `setTimeout` loop, scheduling sources up to 100 ms
  ahead with `source.start(when)`.
- Transition evaluation happens on the same tick using `currentTime + lookahead`; the state machine is
  authoritative for `currentSegment`.
- Voice gain ramps and parameter changes use `AudioParam` automation, never per-sample JS.

This keeps the audio thread free of JS work (NFR-2) and makes the observation log cheap: segment
changes and jumps are logged at decision time, not detected from audio.

### 6.3 Timeline state machine

```mermaid
flowchart TD
    T["scheduler tick<br/>pos = now - segmentStart"] --> J{"jump requested?"}
    J -- yes --> F["start destination voice<br/>at segment start, equal-power crossfade"]
    J -- no --> E{"pos >= segment.end?"}
    E -- no --> R["continue"]
    E -- yes --> L{"segment.loop?"}
    L -- yes --> W["seek to segment.start<br/>sample-accurate, no fade"]
    L -- no --> N{"next segment?"}
    N -- yes --> R2["advance playhead into it<br/>no new voice"]
    N -- no --> S["stop instance<br/>normal completion"]
```

Ordering rules that must be literal in code, because the fixtures assert them:

1. A requested jump is applied before end-of-segment handling, so a same-block jump wins.
2. A looping segment seeks to its start only when `pos` reaches its end; there is no crossfade and no
   new voice (`SEG-5`).
3. Linear progression is a playhead position change only — no voice, no crossfade, no log entry
   beyond the segment change (`SEG-6`).
4. A jump always lands at the destination segment's start, even if the source is mid-segment (`JMP-5`).
5. An unknown segment id is rejected before any state changes (`JMP-6`).
6. `edgeFadeSec` shapes voice envelopes and never delays a decision.

### 6.4 Crossfade and edge fades

`JMP-2` requires an equal-power handover; `EVT-12` requires that no start, stop, truncation or hard
switch clicks even when `crossfadeSec` is 0.

```mermaid
sequenceDiagram
    participant S as Source voice
    participant D as Destination voice
    Note over S,D: jump starts at t0, crossfadeSec = c
    S->>S: equal-power fade-out over c
    D->>D: start at targetOffset, equal-power fade-in over c
    Note over D: edge fade suspended while the crossfade is active
    S->>S: stop and release buffers at t0 + c
```

- Destination voice is created immediately, positioned at `targetOffset`, with its own FX state.
- Source gain follows `cos(t·π/2)`, destination `sin(t·π/2)`, written with
  `setValueCurveAtTime` where the curve length allows, otherwise precomputed equal-power ramps.
- Source stops and releases buffers at the end of the ramp.
- `crossfadeSec = 0`: the source stops on the same block, and both voices get their `edgeFadeSec`
  ramps, so the switch is sample-safe.
- Edge fades are also applied on instance stop (EVT-8), layer truncation (LAY-7) and segment entry
  with no overlap.
- **Bug to avoid:** applying both an edge fade and a crossfade to the incoming voice produces audible
  dip in the middle of the overlap. The incoming voice's edge fade is suspended for the crossfade
  duration (asserted by AC-22/AC-23).

### 6.5 Parameters and envelopes

- A `ParamBinding` holds the current value, the target `AudioParam` (or gain node for event gain), the
  compiled envelope (sorted points + curve functions) and the legal range.
- Timeline envelopes are evaluated at 60 Hz on the scheduler tick, not per sample — sufficient for
  `cutoffHz` sweeps and consistent with `PAR-10`'s smoothing window.
- Parameter-domain envelopes were removed in v1; provider parameters carry their own normalized 0–1
  interpretation and timeline envelopes output in the target's unit/range.
- All writes go through `setTargetAtTime(value, now, 0.01)` except `step` curves
  (`setValueAtTime(value, now)`).
- Parameter writes against a bypassed/unsupported FX node resolve to a no-op with one diagnostic
  (`FX-5`), never an exception. Provider-owned parameters are ignored by the reference player until a
  provider host is available.
- The envelope evaluator takes a `scope` argument internally (`event` today, `segment` if Q5 adds it),
  so the time base is one function, not two code paths.

### 6.6 FX support table

| Type | Web Audio mapping | Notes |
| :--- | :--- | :--- |
| `gain` | `GainNode` | `gainDb` → linear. |
| `lowpass` / `highpass` / `bandpass` / `peaking` / `lowshelf` / `highshelf` | `BiquadFilterNode` | `cutoffHz` → `frequency`, `q`, `gainDb` → `gain`. |
| `compressor` | `DynamicsCompressorNode` | `thresholdDb`, `ratio`, `attackMs`, `releaseMs`, `kneeDb` map 1:1; no lookahead control. |
| `delay` | `DelayNode` + feedback `GainNode` + wet/dry `GainNode` | `timeMs`, `feedback` (clamped < 1), `mix`. |
| (unsupported in v1) reverb | — | `reverbSend` is a documented optional capability (Q10). |

`FX-4` requires a declared support table; the player exposes it via `runtime.supportedFxTypes`, and
`runtime.supportedCodecs`, so the conformance runner can skip or assert capability errors deliberately.
The standard FX profile is optional (`FX-7`): a zero-FX runtime is valid and documented in the
capability manifest. Custom effects and generator sources are provider-backed and are not part of the
reference player's built-in table until a provider host exists.

### 6.7 Randomness, retrigger cooldown and determinism

- One seeded PRNG (`xoshiro128**` or PCG32) per runtime instance; the seed is public API.
- Selection state lives per `(eventId, layerId)` (`PLA-6`), which is why shuffle semantics survive
  across one-shot triggers.
- Weighted selection: cumulative weights over the eligible candidate set, one uniform draw, no
  rejection loop (stable across implementations). Shuffle uses a weighted Fisher–Yates pass at refill.
- `avoidImmediateRepeat` is enforced inside the candidate set, not by retry.
- **Event cooldown** is a retrigger gate checked before an action instance starts. After an accepted
  start, further triggers are rejected and logged until `now - lastStart >= cooldownSec` (EVT-13). It
  never delays, queues or changes which variation would have played.
- **Scatter cooldown** is a separate, best-effort filter applied *before* weighted item selection: an
  item inside its window is excluded; if every candidate is cooling, the full set is used and
  `cooldown_override` is logged (SCT-9, SCT-10).
- Per-voice pitch/gain randomisation is drawn once, in a documented order (layer order, then playlist
  item), so a seeded run is reproducible even with multiple layers.
- Selection and cooldown state reset on bank reload only.
- **Scatter** reuses the same PRNG and state, but consumes it in a fixed order per spawn: interval
  jitter, item pick, pan, gain, pitch. Spawn times are computed from the layer start, so a re-seed or a
  changed `spawnRate` produces a new but equally reproducible schedule (SCT-2, AC-41).
- `spawnRate` changes are applied at the next scheduled interval rather than by rebuilding the whole
  pass, so thinning a rain bed does not restart it (SCT-8, AC-44).

### 6.8 Audio loading and codecs

| Codec | Browser support | Gapless metadata | v1 status |
| :--- | :--- | :--- | :--- |
| WAV PCM | Universal | n/a (sample-exact) | Required |
| Ogg Vorbis | Chrome, Firefox, Edge; Safari via WebKit builds | Granule-position trim | Required |
| Opus (Ogg) | Chrome, Firefox, Edge, Safari 17+ | Pre-skip + end trim | Optional |
| FLAC | Chrome, Firefox, Edge, Safari 16+ | n/a | Optional |
| MP3 | Universal | Encoder delay/padding, no reliable trim | Optional, warned in loops |

- Decode through `decodeAudioData`; the runtime re-encodes nothing and resamples implicitly to the
  context rate (BANK-12).
- The headless runner uses the same decode path under Node with a buffer-backed shim, so a codec
  failure in a fixture fails in CI rather than only in a browser.
- Codec mismatch is detected by container sniffing, not by extension (BANK-13), and is validated at
  bundle level before any decode.

## 7. Conformance harness

### 7.1 Adapter contract

A runtime under test implements a narrow interface, so the suite is not Web-Audio-specific:

```ts
interface BankAdapter {
  load(bank: Bank, opts: { seed: number; bundle: string }): Promise<void>;
  trigger(eventId: string, at: number): void;       // seconds on the test clock
  startTimeline(                       // instanceId is the script alias
    eventId: string,
    at: number,
    instanceId: string,
  ): void;
  stop(instanceId: string, at: number): void;
  gotoSegment(
    instanceId: string,
    segmentId: string,
    at: number,
    opts?: { crossfadeSec?: number },
  ): void;
  setParameter(name: string, value: number, at: number): void;
  advance(to: number): void;                         // move the clock without another operation
  capabilities(): { codecs: string[]; fxTypes: string[] };
  takeLog(): Observation[]; // ordered: segment entries, jumps, voice starts/stops, variation picks, spawns
}
```

The Web Audio player implements this directly. For non-TypeScript adapters — the C++ preview/exporter
and CsoundUnity — the same contract runs over a process boundary: a JSON-lines protocol on
stdin/stdout (`load`, `trigger`, `startTimeline`, `setParameter`, `capabilities` in; `observation`
lines out). The runner spawns the adapter binary or the game's test harness and diffs the same logs,
so the preview engine and every runtime are held to identical fixtures (EXP-17).

### 7.2 Fixture format

```
conformance/fixtures/<case-id>/
├─ bank.json
├─ audio/*              # generated: short sine/noise bursts, WAV + at least one Vorbis case
├─ script.json          # { seed, events: [{at, op, args}], duration }
└─ expected.json        # { log: [...], diagnostics: [...] }
```

`script.json` is the only place time appears. `expected.json` is reviewed by hand for the semantic
cases and regenerated from the reference runtime only for regression pinning (never for the cases that
define the spec).

### 7.3 Deterministic test audio

`tools/make-fixtures` synthesises tiny assets (0.2–2 s) with known spectra, in both WAV and Ogg
Vorbis, so:

- spectral assertions in AC-29/AC-30 are meaningful;
- loop-gap assertions in AC-8/AC-23 have a ground truth;
- fixtures stay small enough for git;
- no third-party sample licensing enters the repo.

Audio-level assertions (click-free crossfade, filter sweep, gapless loop) run through
`OfflineAudioContext` and assert on derived features (peak discontinuity, band energy, loop seam
energy), not on exact samples.

## 8. REAPER front-end (Phase 6)

Native C++ extension (D7). Preview is a tool feature (D11), so nothing here changes the schema. The
preview audio mechanism is Q21/Q22, both proposed with defaults.

### 8.1 Shape

- CMake project against the REAPER SDK. Targets: Windows x64 (MSVC) and macOS universal (Clang/Xcode);
  Linux optional. Signing and notarisation belong to the release job, not to each developer.
- `src/model/` is a single C++ implementation of the bank model and of segment/jump/parameter logic,
  shared by export and preview. This is the main defence against preview drifting from export
  (EXP-17).
- Bank metadata lives on the top-level bank folder: `SPROUT_BANK_ID`, `SPROUT_BANK_NAME`, plus
  bank-scoped parameters in extension state. Event metadata lives inside a bank: `SPROUT_EVENT_ID`,
  `SPROUT_EVENT_TYPE`, per-region `SPROUT_SEGMENT_ID` and `SPROUT_SEGMENT_LOOP`. Projects stay
  readable and portable (`EXP-5`, `EXP-25`).
- UI: SWELL, or a bundled ReaImGui if UI velocity matters more than zero dependencies (T5).
- `protocol/` exposes the JSON-lines adapter (§7.1), so the preview engine is held to the same
  fixtures as any runtime (EXP-17).

### 8.2 Authoring workflow (designer-facing)

1. Create or select a bank folder → top-level folder holding the bank ID, name and bank parameters
   (`EXP-25`…`EXP-27`).
2. Create an event inside that bank (action or timeline) → new folder track, styled, cursor at 0
   (`EXP-2`, `EXP-20`).
3. Add layers as child tracks. A playlist layer stacks one variation per lane; a scatter layer's items
   are its spawn pool (`LAY-1`, `LAY-2`, `PLA-*`, `SCT-1`). Layer, item and take FX are baked; group
   and event folder FX become bank FX (`EXP-11`, `EXP-31`).
4. For timelines: draw regions for segments (`EXP-4`) and set the start segment and loop flags in the
   inspector. There is no transition editor in v1.0.0.
5. Add bank FX on group or event folders with the Sprout FX editor. The folder FX remain audible in
   preview and are bypassed during export; canonical parameters are written to the manifest
   (`EXP-32`).
6. Preview with the cheapest mode the event needs (§8.3, `EXP-24`).
7. Validate: the inspector runs the validator and lists problems against tracks, regions and markers.
8. Export: choose a destination root, the banks to publish and the audio format, then render, validate
   and swap the whole set atomically (`EXP-6`, `EXP-7`, `EXP-29`).

### 8.3 Preview architecture — conduct, realise, render

> **Status update (after T078):** the REAPER-transport preview described in this section was removed.
> Extensions do not get an audio callback or a second playhead, and mutating items, tracks and
> automation during playback was not reliable enough for sample-accurate crossfades. The REAPER
> extension is now authoring/inspection/export only. Real-time auditioning moves to a separate Sprout
> Preview plugin (tasks T094–T110), which owns its own audio callback and currently reads project
> media through an atomic preview session written by the extension. Provider-backed FX and runtime
> parameter sliders are implemented; scatter and action-only generator sources remain. The portable
> preview core described below remains the seed for that plugin.



Preview is REAPER's transport plus the minimum extension work an event needs (D14). It is not a
second player, and none of it touches the bank.

> **Historical:** the conduct/realise/render model below is superseded by D18/D20 and spec §10.4.
> It is retained for context; the current preview is the standalone plugin with provider-backed FX,
> parameters and action-only generator sources.

| Mode | REAPER | Extension | Used for | Requirement |
| :--- | :--- | :--- | :--- | :--- |
| **Conduct** | Plays tracks | Mutes every other event folder (leaving buses/returns alone), loops the segment region, switches the active playlist lane, seeks on a jump | Action events, simple loops, playlists | EXP-16, EXP-21, EXP-22 |
| **Realise** | Plays placed items | Writes the scatter spawn schedule as items (one per spawn, with pan/gain/pitch) | Scatter layers | EXP-23, AC-48 |
| **Render** | Plays rendered material | Renders the active segment with parameters applied and crossfade automation | Crossfaded jumps, non-mappable parameters | EXP-17 |

**Conduct.** Event isolation is a mute, not a solo, so it composes with whatever the mixer is doing;
previous mute state is restored on stop (`EXP-19`, AC-46). Playlist variation switching flips the
active lane, and the pick comes from `src/model/` — weights, `avoidImmediateRepeat` — never a
uniform random mute (`EXP-22`, AC-47). This is the cheapest mode and preserves REAPER's FX and
monitoring, which is why an action event never leaves it.

**Realise.** A scatter layer has no linear audio to play: transport would sit silently through the
5–8 s span. So the extension computes the spawn schedule from the shared model and seed and *places
items*, one per spawn, on a hidden preview track, with item pan/gain/pitch (SCT-4). No rendering
happens, so re-seeding or changing `spawnRate` is instant. The schedule is gated by the current
parameter values: at `spawnRate` 0 nothing is placed and the layer is silent (SCT-8, AC-49). This is
also the conformance hook: the realised item list must equal the runtime's spawn observations (AC-48).

**Render.** Two things REAPER's transport cannot do: overlap two playheads for a crossfade, and apply
a parameter whose value changes faster than a control write. Both go through the same renderer as
export, so preview and export agree by construction (`EXP-17`).

Escalation rules:

- Start in the cheapest mode; escalate only when the event demands it (`EXP-24`).
- Any jump with `crossfadeSec > 0` → render. A hard switch can be conducted, but its edge fade
  makes rendering the safe default.
- Any parameter whose target is not a live REAPER control → realise or render. Live-mappable:
  `gainDb`, `pan`, group gain/pan. Not live-mappable: `spawnRate`, `cutoffHz`, and any envelope-driven
  value.
- Debounce parameter changes (~150 ms) and cache by (segment, parameter-set, seed) hash.
- Downgrade at any time; stop restores project state, transport, cursor, selection and mute state.

Residual approximations, reported in the preview (`EXP-24`): bank FX without a stock-plugin equivalent
(Q22); no 3D placement, because preview is stereo and each engine spatialises spawns itself (SCT-7);
and shuffle state, which is simulated from a fresh seed rather than shared with a running game
(PLA-6, PLA-8).

If real-time scrubbing later becomes mandatory, the upgrade is a hosted VST/CLAP engine reusing
`src/model/` with a different audio sink. The bank format does not change.

### 8.4 Export pipeline

| Step | Mechanism | Notes |
| :--- | :--- | :--- |
| Enumerate banks | Walk top-level bank folders; every event must be a descendant of exactly one | Orphan events fail export (`EXP-25`, AC-51). |
| Collect sources | Per bank: event folder → group folders → layer tracks → variation lanes (playlist) or pool items (scatter) | Stable slugs assigned before rendering (`EXP-9`, `EXP-20`). |
| Render | Per bank into its own staging directory | Fixed settings: 48 kHz, no normalisation, no dither, tail off. |
| Encode | WAV 24-bit default; Vorbis/Opus via REAPER's encoder or an external encoder | Preserve loopable length: no tail padding (BANK-11); verify by re-reading the header. |
| Bake FX | Layer/item/take FX are part of the bounce (`EXP-11`) | Event/group folder FX are bank FX: bypass them while rendering, then serialise them. |
| Validate | Run the validator on every staged bundle, then set-level checks (bank slugs, IDs, collisions) | One failure blocks the whole set (`EXP-12`, `EXP-29`, AC-52). |
| Swap | Move all staged bank directories into place together; on any failure keep the previous set | `EXP-7`, `EXP-13`, `EXP-29`. |
| Report | Tool version, destination, format, per-bank counts, size, duplicate savings, warnings, set totals | `EXP-14`, the only provenance. |

### 8.5 Risks specific to this phase

- *Preview/export drift.* Two implementations of the same semantics is the classic failure. Mitigate
  with one shared `src/model/` and protocol-level fixtures in CI (`EXP-17`).
- *Build and signing burden.* New CMake matrix and notarisation on macOS; budget for it in P6, not
  after the first release.
- *Bake latency.* Debounce and cache per (segment, parameter-set) hash so repeated preview loops are
  instant.
- *Render reproducibility across REAPER versions.* Fixed settings and a fixture comparison (AC-6), plus
  a documented minimum REAPER version.
- *Encoder availability.* REAPER's native encoders vary by platform; Vorbis may require a bundled
  encoder or FFmpeg. Do not make a designer install FFmpeg silently — detect, explain, fall back to
  WAV (T9).
- *Region editing race.* The inspector re-reads regions when `GetProjectStateChangeCount` changes,
  otherwise segments reference deleted regions.
- *Bank set atomicity.* Publishing one bank before the others have validated leaves a mixed set on
  disk. Stage every selected bank, validate all, then swap once (`EXP-29`).
- *Lane API surface.* Free item positioning and fixed lanes have different item-placement APIs; probe
  capabilities instead of assuming REAPER 7 lanes.
- *Language barrier.* Every validation code must carry a REAPER-side instruction, not just a JSON
  pointer (`DOC-3`, EXP-12).

### 8.6 FX authoring and preview providers

FX role is structural, not a per-plugin checkbox:

- layer-track, item and take FX are source processing and are baked;
- group-folder FX become `groups[].fx`;
- event-folder FX become `event.fx`;
- bank-folder FX have no v1 scope and block export.

Folder FX are authored as standard processors or registered extension FX. Export bypasses the folder
chains before rendering, then writes their declared processors to the manifest. A folder FX that
cannot be represented as a standard processor or a registered extension FX is an export error, not a
silent bake.

Bank FX are authored as standard processors. The type and declared parameters live in Sprout
metadata; a REAPER plugin on the folder is a preview representation. Stock REAPER FX may be mapped
through the provider registry, but an unmappable plugin must block export rather than guess. Standard
FX support is optional: a runtime may declare none, some or all types (D17, FX-7).

Bank FX are **runtime FX**: every event/group processor must be targeted by at least one event
parameter (EXP-38). Fixed processing belongs in layer/track/item FX and is baked; an unreferenced bank
processor is an export warning. Runtime parameters are the primary creation path, and adding a
standard/provider processor prompts to expose one (EXP-39). Fixed bus dynamics are the explicit
advanced exception.

Custom engine FX live under `extensions.<vendor>.fx` on the event or group. The bank stores a stable
provider id and only the declared public parameter values — not a plugin path, raw state chunk or the
plugin's full parameter set. Provider parameters are normalized 0–1 and addressed with
`providerParam` (D19, PAR-15).

Providers come from a versioned, content-hashed local registry: built-in standard implementations,
registered stock/JSFX/Cabbage mappings, and native effect/source packages. A provider manifest
declares its id, kind, version, ABI, hash, channels and public parameters (D18, PRV-1…PRV-4); the
formats are `schema/provider.schema.json` and `schema/capabilities.schema.json`. The native SDK lives
in `sdk/` (`provider.h` C ABI, optional `provider.hpp`, examples and host harness). Only
registered providers are loaded; arbitrary VST/CLAP plugins are not. Every provider reports fidelity
(`exact`, `approximate`, `unsupported`) and any tolerance.

Generator sources are a provider kind for procedural action-event layers (for example a donkey call).
They are one-shot and non-seekable in v1; the bank stores the provider id, normalized values and seed
policy, never a binary (SRC-1…SRC-6, D18). Playlist/scatter generator items, seeking and offline
baking are deferred.

Capability manifests make the target explicit (D20, PRV-5): a runtime declares codecs, optional
standard FX and provider ids. Compatibility is `bank requirements ⊆ target capabilities`. Preview is
one optional target; export and bank loading work without it, and export may emit a sibling
`requirements.json` for packaging/CI (EXP-35).

### 8.7 Preview non-goals

Preview is not a runtime: it has no game-side parameter sources, no polyphony budgeting across events,
and no network or host integration. It is not sample-accurate automation, and passing a preview is not
conformance. Those guarantees come from the fixtures (§7) and the exported bundle.

## 9. Testing strategy

| Layer | Tool | What it proves |
| :--- | :--- | :--- |
| Schema | `ajv compile` + meta-schema self-test | Schema is internally consistent and examples validate. |
| Validator | `vitest` per rule family, one failing fixture each | Every documented code is reachable (`VAL-2`, `DOC-3`). |
| Runtime | Headless observation-log tests | `AC-11`…`AC-31`, `AC-41`…`AC-45`. |
| Scatter | Schedule fixtures: seed stability, span clipping, concurrency cap, rate sweep | `AC-41`…`AC-45`; spawn logs are byte-comparable across runtimes. |
| Audio | `OfflineAudioContext` feature assertions | No clicks, filters applied, envelopes advance, loops are gapless. |
| Codecs | Header + decode tests per codec, capability matrix | `AC-7`…`AC-10`; a codec never fails silently. |
| Conformance | Runner over fixtures | Cross-runtime agreement (`CON-2`). |
| Export | Headless REAPER run where available + golden bundle diff | `AC-6`, `AC-32`…`AC-36`. |
| Preview | Fixture run against the C++ engine over the JSON-lines protocol | `AC-37`…`AC-40`; preview decisions match export (`EXP-17`). |
| Native build | CI matrix: MSVC x64 + macOS universal | Both targets compile and link against the pinned SDK. |
| Docs | Link check + code-sample extraction + regenerated tables | `DOC-*` does not rot. |

CI matrix: Node LTS on Windows/macOS/Linux for validator + player; REAPER-dependent jobs are
`workflow_dispatch`/nightly because a licensed REAPER install cannot run on hosted runners reliably.

## 10. Milestones and exit criteria

| Phase | Work | Exit criteria |
| :--- | :--- | :--- |
| **P0** Foundations | Register closed (Q21–Q26 recorded); repo skeleton; workspace/tooling; MIT licence | `pnpm build && pnpm test` green on the skeleton; all decisions recorded in §2 and `spec.md` §10. |
| **P1** Schema | Author `audio-bank.schema.json` + `properties.json` with SD-1…SD-19; showcase, scatter and feature examples | Schema compiles; showcase validates; event cooldown, edge fades, scatter, segments/loops and compressed assets are expressible; no `generatedBy`; no preview fields. |
| **P2** Validator | Bundle resolution, structural stage, semantic rule families, codec probing, CLI, codes doc | `AC-1`…`AC-10` pass; every code has a failing fixture; CLI runs offline. |
| **P3** Player | Loader, graph, FX mapping, variation pools + event cooldown, scatter spawner, transport, crossfade/edge fades, params, observation log, headless mode | `AC-11`…`AC-31`, `AC-41`…`AC-45` pass; demo bank plays in a browser with WAV and Vorbis assets; 64-voice stress test passes. |
| **P4** Conformance | Fixture generator (WAV + Vorbis), runner, TS adapter interface + JSON-lines protocol, CI wiring | `CON-1`…`CON-4`; `AC-6`; a C++ adapter can be driven over the protocol and fails informatively. |
| **P5** Docs | Designer guide, implementer guide, codes reference, README | `DOC-1`…`DOC-4`; a non-programmer can follow the guide to export and play the demo. |
| **P6** REAPER | Native extension: CMake/SDK, banks, menus, styling, inspector, conduct/realise/render preview, validator gate, per-bank render, atomic multi-bank export | `EXP-*`, `AC-32`…`AC-40`, `AC-46`…`AC-55`; preview realisation matches the fixture spawn log; first external designer export |
| **P7** CsoundUnity | Adapter implementing `BankAdapter` against the fixtures; `csound` extension block for `.csd` | All conformance fixtures pass on the Unity adapter; `EXT-*` used for Csound specifics only. |

P1–P2 are serial. P3 can start once the schema can load the showcase; P4 depends on P3's observation
log; P5 runs alongside P3–P4; P6 depends on P2 (validator gate), P4 (adapter protocol) and the Q21
decision.

## 11. Risks

| # | Risk | Impact | Mitigation |
| :--- | :--- | :--- | :--- |
| R1 | Schema churn while the player is being built invalidates fixtures. | Rework, flaky tests. | Freeze `schemaVersion` at P1 exit; changes go through the delta table in §4 and bump the version. |
| R2 | Web Audio timing differences make "deterministic" claims look false. | Credibility of G3. | Log decisions at scheduler time with a fixed lookahead in headless mode; never derive semantics from audio. |
| R3 | Crossfade plus edge fade produce a level dip or a click. | Audible defect fixtures may miss. | AC-22/AC-23 with a discontinuity detector; suspend edge fade during an overlap; offline-render assertions in CI. |
| R4 | Envelope time-base choice (Q5) turns out wrong once a real adaptive track is authored. | Breaking change. | `scope: "segment"` is additive; `event` remains the default and existing banks keep their behaviour. |
| R5 | REAPER render or encoder reproducibility varies by version/platform. | AC-6 fails intermittently. | Pin a minimum REAPER version, fix all render settings, compare JSON strictly and audio by hash within a single version's CI job. |
| R6 | Codec support is declared but not real: an adapter decodes WAV only and mutes the rest. | Banks sound broken in a shipping game. | `AUDIO_UNSUPPORTED_CODEC` is an error, never a silent mute; conformance fixtures include a Vorbis asset (AC-7). |
| R7 | Scope creep (Live Update, zip packaging, sample-accurate preview scrubbing, Cabbage bundling) pulls v1 apart. | Slipped milestone. | Q9/Q21/Q20 defer each; `spec.md` §11 requires a requirement ID, an acceptance criterion and a schema decision before anything is added. |
| R8 | The format grows a second source of truth (schema vs `properties.json` vs docs). | Divergence. | Validator reads `properties.json`; docs generate the property/FX tables from it; CI diffs the generated output. |
| R9 | Designer-facing error messages stay jargon-heavy. | G1 fails in practice. | `DOC-3` requires cause/fix per code; exporter maps codes to REAPER entities; review the message set with a non-programmer. |
| R10 | Preview and export implement the same semantics twice and drift, so what a designer hears is not what ships. | Erodes trust in the tool faster than any crash. | One `src/model/` for both; preview held to the conformance fixtures over the JSON-lines protocol (EXP-17, AC-38). |
| R11 | Native build burden (MSVC, macOS universal, notarisation, SDK versioning) delays P6. | Schedule slip, unreleased tool. | CI builds both targets from the first commit; signing in the release job; SDK fetched and pinned at configure time. |
| R12 | Render latency makes parameter tuning feel unresponsive. | Designers fall back to export-and-listen. | Conduct maps `gainDb`/`pan` live; render only for crossfaded jumps and non-mappable parameters; debounce and cache by hash. |
| R13 | Scatter spawns are non-deterministic across runtimes because PRNG draw order or interval maths differs. | Rain sounds different in the game than in the editor, and fixtures cannot pin it. | Fixed draw order (interval, item, pan, gain, pitch) and integer-friendly interval maths; spawn logs compared verbatim in fixtures. |
| R14 | Preview realisation and the runtime disagree, so what a designer hears is not what ships. | Erodes trust faster than a crash. | Realisation is generated by `src/model/` and compared against the fixture spawn log (AC-48); the runtime's log is the oracle. |
| R15 | Host-driven jumps mean the bank cannot express musical rules; the game must own the state machine. | Designers expect automatic branching from other middleware and may read it as a missing feature. | Document the recommended pattern (parameters + host policy); automatic transitions are the additive v1.1 answer (spec Appendix A). |
| R16 | An event outside a bank, or nested ambiguously, is silently omitted from export. | Missing audio in the game. | Export gate rejects orphan events (`EXP-25`, AC-51). |
| R17 | Publishing banks one at a time leaves a mixed set when one fails. | Runtime loads mismatched banks. | Stage and validate the whole set, swap once (`EXP-29`, AC-52). |
| R18 | Cross-bank audio duplication inflates download size. | Bandwidth and memory. | Report set-level duplication; designers group by load policy (`EXP-10`, AC-55). |

## 12. Open technical questions

| # | Question | Proposed default |
| :--- | :--- | :--- |
| T1 | Does the player need a worker + `SharedArrayBuffer` for exact scheduling, or is a main-thread lookahead scheduler sufficient? | Main-thread lookahead in v1; revisit only if fixtures show jitter beyond one block. |
| T2 | Should `packages/core` be published to npm, or stay private to the repo? | Private until the format is stable; the conformance fixtures are the public surface. |
| T3 | How is the schema versioned in git? | the vendored schema file plus a git tag `schema-v2.0.0`; no submodules. |
| T4 | What is the minimum REAPER version for the front-end? | REAPER 7.x (fixed lanes, stable extension API), documented in the README. |
| T5 | SWELL or a bundled ReaImGui for the extension UI? | SWELL by default (no install for designers); bundle ReaImGui only if UI velocity outweighs the dependency (Q11 is now native, so ReaPack is optional rather than required). |
| T6 | Do we need a `--watch` export mode for live iteration during authoring? | Not in v1; export stays explicit. |
| T7 | Should the repository ship a Unity package in P7, or only the adapter source? | Adapter source + a tagged `.unitypackage` once fixtures pass. |
| T8 | How are `bankId` and event IDs generated (content hash vs UUID)? | UUIDv7 stored in `P_EXT`, never derived from names (`EXP-3`, BANK-9). |
| T9 | How are compressed formats encoded at export without silently requiring FFmpeg? | Prefer REAPER's native encoder; if it cannot emit the chosen codec, offer WAV instead and explain. Never install or download tools at export time. |
| T10 | Is sample-accurate parameter scrubbing required in preview? | Not in v1 (Q21 conduct/realise/render). If required, add a hosted VST/CLAP engine that reuses `src/model/`; the bank format is unaffected. |
| T11 | Is zip packaging ever needed for distribution? | Defer (Q20); a directory copies as well for git and `StreamingAssets`. |
| T12 | How is the REAPER SDK obtained for the build? | Not vendored (licence); a bootstrap script fetches a pinned version at configure time and CI caches it. |
| T13 | How does conduct switch the active playlist variation — fixed-lane comping state or per-item mute? | One item per stacked lane, switched with the lane-play API; fall back to per-item mute where the lane API is unavailable. |
| T14 | How many realised scatter items can REAPER hold before the preview becomes unwieldy? | Cap realisation windows (active segment only, not the whole event) and warn above ~2 000 items; a rate × span estimate is shown before realising. |
| T15 | How does a host spatialise scatter spawns without position data in the bank? | Per spawn, the adapter places the sound in its own scene (its own randomisation, if any). The bank supplies timing, item, gain and pitch; `panSpread` is stereo hinting only (SCT-7). |
