# Sprout — Task Breakdown

Companion to [spec.md](./spec.md) and [plan.md](./plan.md). One task = one reviewable change.

- **ID** is stable; do not renumber.
- **Deps** lists blocking task IDs (empty = ready to start).
- **Done when** is a concrete, checkable outcome — usually a passing fixture.
- Requirement IDs point into `spec.md`; `AC-n` into its acceptance criteria.

Legend: `[ ]` pending · `[~]` in progress · `[x]` done · `[!]` blocked on an open question

Last reconciled 2026-12-13 against the tree: `[x]` means implemented and verified; `[~]` means the
deliverable exists but a done-when criterion is still missing (see the task's **Done when** column).

> **2026-12-12:** T113 and T115 landed: the preview page, host bridge, UI helpers, design tokens, typography, controls and brand mark now live in `ui/` and are inlined into both the extension and plugin builds. The macOS WKWebView focus path was fixed too.

> **2026-12-07:** P6c added for the provider/parameter decisions: standard FX become an optional
> capability profile, providers get a native ABI and manifests, runtime parameters become a first
> class authoring workflow, and generator sources are action-only for v1. T101 (spec/schema/plan),
> T102 (provider/capability manifests), T103 (native provider SDK), T104 (provider registry
> loader), T105 (runtime parameter metadata), T106 (runtime parameter authoring), T107 (export
> parameters/requirements), T110 (runtime profile discovery), T096 (preview handoff), T096a
> (preview-bank parity), T100 (preview FX and runtime parameter sliders), T111 (runtime-FX policy)
> and T112 (parameter-first FX creation) are complete. T113 extracts the shared UI; T114 is in
> progress with a cross-platform workspace host (WebView2/WKWebView). T108 generator sources follow
> once T098 lands.

---

## P0 — Foundations

| | ID | Task | Deps | Requirements | Done when |
| :--- | :--- | :--- | :--- | :--- | :--- |
| [x] | T001 | Add `LICENSE` (MIT) and confirm the working project name. | — | Q13 | `LICENSE` exists; name recorded in `plan.md` §2. |
| [x] | T002 | Rename the spec to `spec.md` and update all cross-links. | — | Q1 | Links in `plan.md` / `tasks.md` resolve. |
| [x] | T003 | Confirm Live Update is out of v1 and ensure no document promises it. | — | Q9 | `spec.md` §3 is the only mention. |
| [x] | T004 | Confirm the preview model (conduct → realise → render), the scatter 3D hint and scatter's v1 inclusion. | — | Q21, Q23, Q24, §10.4 | Register closed; P6 scope fixed. |
| [x] | T005 | Write the root `README.md` (what Sprout is, the three documents, validate/play/export, licence) and scan for stale references. | T001, T002 | DOC-4 | README links resolve; no document refers to superseded drafts. |
| [x] | T006 | Create the monorepo skeleton: `schema/`, `packages/{core,validator,player}`, `conformance/`, `tools/`, `reaper-ext/`, `docs/`. | T005 | plan §3 | `tree` matches plan §3. |
| [x] | T007 | Set up the TypeScript workspace (pnpm + tsconfig project refs + vitest + eslint/prettier), Node LTS pinned. | T006 | D5 | `pnpm build && pnpm test` green. |
| [x] | T008 | Add CI (GitHub Actions) with the Node matrix and a stub job for the native extension. | T007 | NFR-5 | Workflow runs the same commands verified locally; first green run lands on push. |
| [x] | T009 | Write a one-page `CONTRIBUTING.md` covering the fixture-first workflow and requirement-ID references in PRs. | T007 | — | Reviewed by one other person. |
| [x] | T010 | Spike (timeboxed, 1 day): play a 3-layer bank with two crossfading voices in Web Audio; confirm the lookahead scheduler is enough or flag T1. | T007 | NFR-1, NFR-2 | Findings recorded; T1 answered. |

## P1 — Schema v1.0.0

| | ID | Task | Deps | Requirements | Done when |
| :--- | :--- | :--- | :--- | :--- | :--- |
| [x] | T011 | Close the register: Q24 (scatter in v1) and Q25 (density gating) with their proposed defaults, and re-read the requirements for contradictions. | T004 | §10 | No open item blocks schema authoring. |
| [x] | T012 | Author `schema/properties.json`: every scope/property/unit/range pair from the `PROP-*` table, including `layer.spawnRate`, plus per-FX-type params. | T011 | PROP-1…PROP-3, FX-3, SD-17 | JSON loads; validator and docs both consume it. |
| [x] | T013 | Author `schema/audio-bank.schema.json` applying design decisions SD-1…SD-18. | T011, T012 | BANK-*, §4 | `ajv compile` passes. |
| [x] | T014 | Add `groups[]` + event master `fx[]` (SD-2) and `layer.groupId` (SD-3); remove name-based FX targeting (SD-4). | T013 | GRP-1…GRP-5, LAY-6 | Showcase bank uses the new shape. |
| [x] | T015 | Add `extensions` at document/event/layer/FX level with vendor-slug pattern and no core dependence (SD-5). | T013 | EXT-1…EXT-5 | Example with a fake `csound` block validates and is ignored. |
| [x] | T016 | Add `startSegmentId`; remove every preview/authoring field (SD-1) and `generatedBy` (SD-10). | T013 | EVT-3, EXP-15, BANK-3 | Showcase bank has no preview or provenance fields. |
| [x] | T017 | Specify envelope curve maths (`smooth`, `exp`, left-point ownership) and record the Q5 outcome (`event` clock only in v1.0.0). | T013 | ENV-3, SD-9 | Two independent readers agree on the formula. |
| [x] | T018 | Implement scatter in the schema: `Layer` three-way `oneOf`, `Scatter` `$defs`, required span, spawn-rate properties (SD-16, SD-17). | T013, T014 | SCT-1…SCT-8 | Scatter example validates; playlist/audio examples still validate. |
| [x] | T019 | Author `schema/examples/showcase.bank.json`: two events, one action with a playlist, one timeline with a branch graph and groups/FX. | T014, T016 | AC-1 | Validates structurally. |
| [x] | T020 | Write 12–14 minimal examples: action/random, action/cooldown, timeline loop, timeline branch, crossfade, edge fade, groups+FX, both envelope domains, scatter basic, scatter + rate parameter, extensions, mixed codecs. | T014, T016, T018 | CON-4 | Each example validates; each is < 90 lines. |
| [x] | T021 | Write the schema authoring rules and the design-decision log in `schema/README.md`. | T013 | — | A schema change without a decision entry fails review. |
| [x] | T022 | Freeze `schemaVersion: 1.0.0` and tag `schema-v1.0.0`. | T019, T020 | BANK-2, R1 | Tag exists; CI pins the tag. |

## P2 — Validator

| | ID | Task | Deps | Requirements | Done when |
| :--- | :--- | :--- | :--- | :--- | :--- |
| [x] | T023 | `packages/core`: diagnostic type `{ code, severity, pointer, message, hint? }`, bank model types, path rules. | T007, T022 | VAL-2, BANK-1 | Unit tests for path normalisation and escaping. |
| [x] | T024 | Bundle resolver: locate `bank.json`, resolve relative paths, reject absolute/`..`/backslash, check case-insensitive uniqueness. | T023 | BANK-1, BANK-6 | `AC-4` passes. |
| [x] | T025 | Structural stage: ajv 2020-12 with all-errors mode, pointer mapping, strict/lenient property handling. | T024 | BANK-7, VAL-1 | `AC-5` passes; unknown properties rejected outside `extensions`. |
| [x] | T026 | Audio probe: sniff containers (WAV/Ogg/FLAC/MP3), check codec, sample rate, bit depth, channels, existence; implement gapless warnings. | T024 | BANK-4, BANK-5, BANK-10…BANK-13, VAL-6 | `AC-8`, `AC-10` pass; wrong-rate and wrong-container files fail with useful messages. |
| [x] | T027 | Semantic rules — IDs and parameters: uniqueness per scope, name pattern, duplicate target detection, shadowing. | T025 | BANK-9, PAR-2, PAR-3, PAR-7 | `AC-28` passes. |
| [x] | T028 | Semantic rules — segments: geometry, overlap, gap behaviour, `loop` flags, `startSegmentId` and jump targets. | T025 | SEG-1…SEG-7, JMP-6 | `AC-2`, `AC-3` pass. |
| [x] | T029 | Semantic rules — envelopes: monotonic x, domain ranges, point count, curve legality, `exp` positivity warning. | T025 | ENV-1…ENV-3 | Each violation has its own code and fixture. |
| [x] | T030 | Semantic rules — references: layer→group, param→owner/property, FX id uniqueness, playlist weights, scatter pool and span. | T027, T028 | LAY-6, PROP-2, FX-5, PLA-7, PLA-8, SCT-1 | Every dangling-reference case fails with a pointer. |
| [x] | T031 | Semantic rules — warnings: unused parameters/groups, `spawnRate` on a non-scatter layer, `exp` with non-positive endpoints, ambiguous bank targets. | T028, T029 | Q7, SCT-8, ENV-3 | Warnings never fail unless `--strict-warnings`. |
| [x] | T032 | CLI: `sprout-validate <bundle>` with human and `--json` output, exit codes, `--strict-warnings`, `--lenient`. | T025…T031 | VAL-3 | Usable from CI and from the exporter. |
| [x] | T033 | `docs/validation-codes.md`: table of every code with cause, fix and REAPER remediation where applicable. | T032 | VAL-2, DOC-3 | CI fails if a code lacks a doc entry. |
| [x] | T034 | One failing fixture per code, generated as small bank deltas so they stay readable. | T032 | CON-4 | Diagnostic catalogue coverage is 100%. |

## P3 — Reference runtime (Web Audio)

| | ID | Task | Deps | Requirements | Done when |
| :--- | :--- | :--- | :--- | :--- | :--- |
| [x] | T035 | `bank/load.ts`: fetch, validate via the validator package, build indices, reject on error. | T032 | BANK-5, NFR-6 | Showcase loads; a broken bundle fails with the validator's message. |
| [x] | T036 | `audio/buffers.ts`: decode WAV and compressed codecs, LRU cache, mono/stereo, declared codec capability, container sniffing. | T035 | BANK-10…BANK-13, NFR-3 | `AC-7`, `AC-9` pass; no decode inside the scheduler tick. |
| [x] | T037 | `playlist/select.ts`: seeded PRNG, weighted draw, weighted Fisher–Yates shuffle, round-robin cursor, per `(eventId, layerId)` state, `avoidImmediateRepeat`, `concurrent`. | T035 | PLA-1…PLA-7 | `AC-11`…`AC-13`, `AC-16`, `AC-17` pass. |
| [x] | T038 | `playlist/scatter.ts`: interval + jitter schedule, fixed draw order, item/pan/gain/pitch per spawn, `maxConcurrent`, `maxSpawnCount`, span clipping and tails, `spawnRate` changes at the next interval. | T037 | SCT-1…SCT-8 | `AC-41`…`AC-45` pass. |
| [x] | T039 | `graph/voice.ts`: build source→layer gain→group bus→FX→event gain/pan→out for a whole event instance, including scatter sources. | T035, T036 | GRP-3, LAY-1…LAY-4, SCT-6 | 3-layer demo mixes correctly. |
| [x] | T040 | `graph/fx.ts`: implement the v1 support table, expose `supportedFxTypes()`, strict/lenient unknown-type behaviour. | T039 | FX-1…FX-4, AC-31 | Biquad and compressor chains audibly and measurably work. |
| [x] | T041 | `graph/params.ts`: bindings, smoothing (`setTargetAtTime` 10 ms), clamping, unknown-name diagnostics, duplicate-target guard. | T039 | PAR-5, PAR-9, PAR-10 | `AC-26` passes. |
| [x] | T042 | Envelope compiler + evaluator: three domains, four curves, hold-outside-range, monotonic elapsed time, `scope` hook reserved for v1.1. | T041 | ENV-1…ENV-6 | `AC-27` passes; unit tests per curve. |
| [x] | T043 | `timeline/transport.ts`: segment playhead with the exact ordering rules in plan §6.3 — linear progression, loop seek, host jump. | T039, T041 | SEG-*, JMP-*, EVT-10…EVT-12 | `AC-18`…`AC-21`, `AC-25` pass. |
| [x] | T044 | Jump crossfade + edge fades: destination voice at the segment start, equal-power ramps, edge-fade suspension during overlap, `crossfadeSec = 0` hard switch that cannot click. | T043 | EVT-11, EVT-12, JMP-2 | `AC-21`, `AC-22` pass with a discontinuity detector. |
| [x] | T045 | Mid-timeline entry: layers start offset into their file, ended layers skipped, future layers scheduled, scatter for the remaining span (LAY-3, SCT-3). | T043 | LAY-3, SCT-3, AC-24, AC-42 | `AC-24`, `AC-42` pass. |
| [x] | T046 | Voice management: `maxVoices`, all four steal policies, rejection return value, voice-stolen observation. | T039 | EVT-6, AC-14, AC-15 | Both steal fixtures pass. |
| [x] | T047 | Public runtime API + stop with fade + idempotency + capability query (codecs, FX types). | T043 | EVT-8, EVT-9 | API documented with a runnable snippet. |
| [x] | T048 | `observe.ts` + `headless.ts`: observation log including spawn records, scripted schedule on a virtual clock, debug graph dump. | T047 | CON-2, CON-3, NFR-8 | The showcase runs headless in Node with no audio device. |
| [x] | T049 | Browser demo page: load a bundle, trigger events, parameter sliders, live transport display, codec indicator, scatter-rate control. | T047 | G1, AC-33 | A designer can drive the demo without reading code. |
| [x] | T050 | Performance pass: 64 voices × 8 layers stress test with mixed WAV/Vorbis sources and a high-rate scatter, buffer reuse, no allocations in the tick. | T048 | NFR-4 | Stress test runs without xruns on a 4-year-old laptop. |

## P4 — Conformance suite

| | ID | Task | Deps | Requirements | Done when |
| :--- | :--- | :--- | :--- | :--- | :--- |
| [x] | T051 | `tools/make-fixtures`: synthesise deterministic assets (sine sweeps, noise bursts, impulses) as WAV and Ogg Vorbis at 48 kHz. | T007 | CON-1, plan §7.3 | Regenerating yields byte-identical files. |
| [x] | T052 | Define the `BankAdapter` interface, the JSON-lines protocol for out-of-process adapters, and the `script.json` / `expected.json` formats; document them for third parties. | T048 | CON-2, CON-3 | A stub adapter (TS and a shell-backed one) passes a trivial fixture. |
| [x] | T053 | Fixtures for action events: variation modes, weights, randomisation ranges, voice stealing and the event retrigger cooldown. | T037, T051 | CON-4, AC-11…AC-17 | Fixtures pass on the reference runtime. |
| [x] | T054 | Fixtures for scatter: seed stability, span clipping, mid-span entry, concurrency cap, rate sweep, pan spread, spawn-log equality. | T038, T051 | CON-4, AC-41…AC-45 | All pass; spawn logs are reviewed by hand. |
| [x] | T055 | Fixtures for timeline events: linear progression, loop seek, jump crossfade, hard-switch click check, loop into a non-looping tail, unknown-segment jump. | T044, T045, T051 | CON-4, AC-18…AC-25 | All pass; expected logs reviewed by hand. |
| [x] | T056 | Fixtures for parameters/envelopes/FX/audio: both envelope domains, loop continuity, duplicate target, filter sweep spectral check, group routing energy check, compressed asset playback and gapless loop. | T042, T040, T051 | CON-4, AC-7, AC-8, AC-26…AC-31 | All pass. |
| [x] | T057 | Runner: execute a fixture directory against any adapter, diff logs with a readable diff, exit non-zero. | T052, T053 | CON-2 | `pnpm conformance` green. |
| [x] | T058 | Wire fixtures + runner into CI, including validating every example and every fixture bundle. | T057 | VAL-4, CON-4 | CI blocks a PR that breaks a fixture. |
| [x] | T059 | Reproducibility test: generate a bundle from a fixed source tree twice and compare every byte, audio included. | T058 | AC-6, EXP-8 | Test exists and is wired to the exporter when P6 lands. |
| [x] | T090 | Audio-duration warnings, follow-up to T026/T031: layer shorter than its source, unequal `concurrent` items. Needs source durations (WAV byte rate, Ogg granule). | T026, T031 | Q7, LAY-7 | Warnings name both lengths. |

## P5 — Documentation

| | ID | Task | Deps | Requirements | Done when |
| :--- | :--- | :--- | :--- | :--- | :--- |
| [~] | T060 | `docs/designer-guide.md`: bank/event/layer, both event types, variation modes, event cooldown, scatter, segments/loops/jumps, groups/FX, parameter sliders, preview modes, field cheat sheet, and the v1 boundary. | T022 | DOC-1, DOC-4 | A non-programmer exports and plays the demo using only this guide. |
| [x] | T061 | `docs/implementer-guide.md`: playback contract keyed by requirement ID, minimum viable runtime checklist, codec/FX capability declaration, per-spawn spatialisation guidance, extension guidance. | T048 | DOC-2, EXT-3, SCT-7 | A third-party adapter author can start without reading source. |
| [x] | T062 | Generate the property/FX parameter reference tables from `properties.json` so docs cannot drift. | T012, T060 | R8, PROP-1 | CI regenerates and diffs the tables. |
| [~] | T063 | Finish the root `README.md` with a working quick start: validate a sample bank, run the player, export from REAPER. | T060 | DOC-4 | Quick start verified on a clean machine. |

## P6 — REAPER front-end (native extension)

| | ID | Task | Deps | Requirements | Done when |
| :--- | :--- | :--- | :--- | :--- | :--- |
| [x] | T064 | Native scaffold: CMake against the pinned REAPER SDK, main menu, docked SWELL window, platform capability probes, CI build matrix (MSVC x64 + macOS universal). | T004 | EXP-1, plan §8.1 | Extension loads on both platforms and opens the dock. |
| [x] | T065 | Shared C++ model in `src/model/`: bank loading, segments, loops, jumps, parameter and envelope evaluation, playlist selection, scatter scheduling. Unit-tested, no REAPER types. | T064 | EXP-17, JMP-2, PLA-9, SCT-2 | Model unit tests mirror the reference-runtime fixtures. |
| [x] | T066 | Authoring layout: bank folders at the top level, event folders inside exactly one bank, group folders, layer child tracks, one variation per stacked lane, scatter pool items (SD-18). | T064 | EXP-20, EXP-25 | A project built by hand matches the layout the exporter expects. |
| [x] | T067 | Bank and event creation: create a bank folder with `P_EXT` ID/name, then create events inside the selected bank with styling (colour + icon/text), cursor to sample 0 and UUIDv7 IDs. | T064 | EXP-1, EXP-2, EXP-3, EXP-25, BANK-9 | Action and timeline events are distinguishable without colour; a created bank appears in the tree. |
| [x] | T068 | Canonical metadata keys (bank ID/name and parameters, event ID/type, segment IDs/loops) with serialise/deserialise round-trip and validation on load (report, never silently repair). | T067 | EXP-5, EXP-26 | A hand-edited bad key reports the exact problem. |
| [x] | T069 | Region→segment mapping and the segment inspector (start segment, loop flags, live validation; variation-pool editing lands with layer metadata in T070). | T068 | EXP-4, PLA-8, SEG-5 | A designer builds the showcase graph without touching JSON. |
| [x] | T070 | Layer/variation detection from tracks and stacked lanes; scatter pool detection; stable slug assignment with collision check. | T066, T068 | LAY-1, EXP-9 | Renaming a track does not change exported IDs or filenames. |
| [x] | T071 | Per-bank render pipeline: staging directory per bank, fixed settings, dedupe identical sources within a bank, encode without tail padding, verify headers (layer/take and parent-folder FX baked). Shared by export; the preview plugin reads project media directly and needs parity work (T096a). | T070 | EXP-6, EXP-10, EXP-11, EXP-29, BANK-11 | Each staged bundle contains only its own referenced assets at 48 kHz and loops without padding. |
| [x] | T072 | Export dialog: destination root, all-or-subset bank selection, audio format (WAV default, compressed optional), overwrite policy with explicit confirmation, unrelated files never deleted (WAV only; bank.json is now published and validated). | T070 | EXP-6, EXP-30, EXP-13, AC-36 | Declining to replace writes and deletes nothing; subset selection is explicit. |
| [~] | T073 | Export gate: run the validator on every staged bundle, then set-level checks (bank slugs, IDs, collisions); atomic swap of all selected banks, previous set preserved on failure (native manifest/WAV gate round-trips groups/scatter and the emitted manifest validates against the schema; rollback set swap; shared conformance validator wiring pending). | T071, T032 | EXP-7, EXP-12, EXP-29, AC-32 | Native manifest/WAV set gate covers `AC-32` and `AC-52`; shared TS validator wiring remains a CI follow-up. |
| [x] | T074 | Export report: tool version, destination, format, per-bank counts, voice budget, size, duplicate savings, warnings and set totals. | T073 | EXP-14 | Report is readable by a non-programmer. |
| [x] | T075 | Preview conduct — isolation and looping: removed from the REAPER extension. REAPER is now authoring/export only; real-time auditioning moves to the Sprout Player plugin (T094). | T066, T068 | EXP-21, AC-46 | Superseded by T094. |
| [x] | T075a | Preview transport shortcut: removed with the REAPER preview runtime. The plugin owns playback and transport. | T075 | EXP-21, AC-46 | Superseded by T094. |
| [x] | T076 | Preview variation switching: removed from the REAPER extension; the shared selection model will drive the Sprout Player plugin instead. | T065, T075 | EXP-22, AC-47 | Superseded by T094. |
| [x] | T077 | Preview realise — scatter: removed from the REAPER extension; the Sprout Player plugin will realise the shared spawn schedule. | T065, T075 | EXP-23, SCT-8, AC-48, AC-49 | Superseded by T094. |
| [x] | T077a | Track context menus and property dialogs: add Sprout entries to REAPER's `Track control panel context` menu, edit variation-pool mode/weights and scatter rates/randomisation/counts in place. Preview restart was removed with the transport preview runtime. | T076, T077 | EXP-22, EXP-23, AC-47, AC-48 | Playlist/scatter settings are editable from a right-click without JSON. |
| [x] | T077b | Slider property editor: native trackbar dialogs with editable numeric values, Apply/Revert/Close, and a variation selector for variation-pool weights (Windows; macOS keeps the text prompt). | T077a | EXP-22, EXP-23, AC-47, AC-48 | Playlist and scatter settings are editable with sliders; exact values can be typed. |
| [x] | T077c | macOS slider editor: superseded by T114 — macOS uses the workspace sliders for variation-pool and scatter values instead of a second SWELL dialog. | T077b | EXP-22, EXP-23 | macOS users edit playlist/scatter values with sliders in the workspace. |
| [x] | T078 | Preview render — jumps and parameters: removed from the REAPER extension after the transport/deck/automation approach proved unreliable. The portable planner, equal-power crossfade, click detector and render cache remain as the seed for the Sprout Player plugin (T094); the REAPER extension no longer drives preview playback. | T071, T075 | EXP-24, EXP-17 | Superseded by T094. |
| [ ] | T080 | Round-trip acceptance: export twice, validate every bank, load each in the reference player and in the Sprout Player plugin, and compare the segment and jump sequence with the expected observation log. | T074, T094, T049 | AC-33, AC-34, AC-35, AC-50 | Demonstrated on a project with two banks. |
| [ ] | T081 | Designer trial: one external non-programmer authors two banks, auditions them in the preview plugin and exports a real sound set including a scatter layer; log every confusion and fix the top five. | T080, T060 | G1 | Trial notes committed; blocking confusions resolved. |
| [x] | T082 | Bank model in the extension: detect top-level bank folders, read/write `bankId`/name, reject orphan and ambiguous events, derive bank slugs with collision checks (parameters land with T083). | T064, T066 | EXP-25, EXP-26, EXP-28 | Orphan and ambiguous events fail with a named track (`AC-51`). |
| [x] | T083 | Bank inspector: create/rename banks and edit bank-scoped parameters. | T068, T082 | EXP-27, AC-53 | Two banks can hold different `reverbSend` values that survive export. |
| [x] | T084 | Multi-bank staging and layout: one staging directory per bank, `<root>/<slug>/`, slug collision checks, per-bank manifests (bank.json for action/timeline, audio, playlist, bank parameters, `groups[]` with `layer.groupId`, and scatter with a span derived from the event; FX roles land in T084a–T084d). | T071, T082 | EXP-28, EXP-9, AC-50 | Two banks export to two self-contained bundles. |
| [x] | T084a | Bank FX scope and export: event/group folder FX are declarative bank FX (declared in `SPROUT_FX`), layer/item/take FX are baked; folder chains are not rendered and canonical processors are written to the manifest. Bank-folder FX block export. | T070, T071 | EXP-11, EXP-31, AC-56 | A low-pass on a group folder appears in `bank.json` and the bounce is dry. |
| [x] | T084b | Bank FX inspector: add/remove/edit/reorder core processors on event and group folders, store canonical type/params in extension state; existing folder FX remain the preview representation until T084c adds provider mapping. | T084a | EXP-11, EXP-32, AC-56 | A designer builds a group low-pass chain without editing JSON or guessing plugin state. |
| [x] | T084c | Preview FX provider registry: versioned, hash-pinned provider list; map core FX to stock/JSFX/Cabbage; no arbitrary VST/CLAP; report provider fidelity, and verify each event/group folder's actual FX against the registry (present/missing/unsupported/unregistered) without loading plugins or modifying the project. | T084b | EXP-18, EXP-32, EXP-33, AC-57 | A registered Cabbage low-pass previews a core low-pass and the report names the approximation. |
| [x] | T084d | Custom extension FX: `SPROUT_EXT_FX` on event/group serialises under `extensions.<vendor>.fx` as a stable provider id plus declared public parameters only; preview resolves the same descriptor through the provider registry (unregistered ids stay unsupported). | T084b, T084c | EXT-1…EXT-5, EXP-33 | A custom Cabbage FX serialises provider id + parameters, never raw plugin state. |
| [x] | T085 | Export-set atomicity: validate every staged bundle and the set as a whole (case-insensitive slug and cross-bank `bankId` uniqueness), then swap all selected banks together. | T073, T084 | EXP-29, AC-52 | A failure in one bank leaves every previous bundle unchanged. |
| [x] | T086 | Subset export and duplication report: publish selected banks only, leave others untouched, report cross-bank duplication. | T085 | EXP-30, EXP-10, EXP-14, AC-54, AC-55 | Subset export leaves unselected banks byte-identical on disk. |

## P6b — Sprout Player plugin (supersedes REAPER transport preview)

| | ID | Task | Deps | Requirements | Done when |
| :--- | :--- | :--- | :--- | :--- | :--- |
| [~] | T094 | Host-neutral preview runtime: bundle/event loading, WAV/Vorbis decoding, multi-layer gain/pan mixing, segments, loops and crossfades. | T065, T078 | EXP-17, EXP-24, JMP-2, PLA-*, SCT-* | Timeline fixtures play with sample-accurate crossfades; scatter remains. |
| [~] | T095 | Sprout Player plugin (CLAP/VST3/AU via Lattice): background loading, session watcher, native multi-layer engine and webview play/stop/jump UI. | T094 | EXP-24, AC-46, AC-47, AC-48 | WAV/Vorbis timeline events audition in REAPER without editing the project; MP3 and a native file picker remain. |
| [x] | T096 | REAPER handoff: `Preview in Sprout Player` writes an atomic single-event preview bank and session file, then opens/reuses the plugin on a dedicated Sprout Player track. | T095, T084 | EXP-24, AC-46 | The selected event auditions automatically with no manual path entry; the preview bank preserves groups, FX descriptors and parameters (T096a). |
| [x] | T096a | Preview-bank parity: preserve groups, group gain, FX descriptors and bank/event parameters in the generated preview bank instead of flattening layers. | T096, T084d | EXP-18, EXP-31, EXP-33 | The preview bank carries the same groups, group gain/pan, standard/extension FX and parameters as the exported event; audible FX/parameter playback follows in T100. |
| [ ] | T097 | Cross-host validation: run the VST3 and AU builds in at least one non-REAPER host, and verify state restore, sandboxed file access and host file dialogs. | T095 | EXP-24 | The same bundle loads and restores in REAPER plus one VST3 and one AU host. |
| [x] | T098 | Preview variation pools and action triggering: one-shot action events plus variation selection, weights, avoid-repeat, event retrigger cooldown and concurrent mode in the plugin engine; cover the P4 playlist fixtures. | T094 | PLA-* | Action previews play once; variation selection implements random, shuffle, round-robin and concurrent; triggers inside the event cooldown are rejected. |
| [x] | T099 | Preview scatter: spawn scheduling, concurrency/stealing, pan/gain/pitch randomisation and cooldowns; pass the P4 scatter fixtures. | T094, T098 | SCT-* | Scatter fixtures match the reference observation log. Preview schedules spawns deterministically per pass and renders concurrency, pan/gain/pitch randomisation and cooldown. |
| [x] | T100 | Preview FX and runtime parameters: host built-in standard FX and registered effect providers, bind exposed 0–1 parameters from the bank, and show grouped sliders. No host automation; timeline envelopes follow once provider binding is stable. | T094, T096a, T104, T105, T106 | EXP-17, EXP-18, PAR-10, PROP-* | A provider effect and its exposed parameters match the reference observation log; moving a slider is audible. |
| [ ] | T079 | Native plugin conformance: run the P4 fixtures through the plugin engine in CI and compare observation logs. | T094, T057 | CON-2, CON-3 | Plugin and reference runtime produce identical logs on every fixture. |

## P6c — Provider runtime and runtime parameters

| | ID | Task | Deps | Requirements | Done when |
| :--- | :--- | :--- | :--- | :--- | :--- |
| [x] | T101 | Reconcile spec/plan/schema with the provider-first decisions: standard FX are an optional capability profile (zero is valid); drop `unit` and parameter-domain envelopes from `Parameter`; add `providerParam` targeting for extension FX and generator layers; add action-only `generator` layers; define provider/capability manifests and make preview validation optional. Add the new requirement IDs for providers, sources and capability profiles. | T013 | PAR-1…PAR-14, ENV-1…ENV-6, FX-1…FX-6, EXP-18, EXP-31…EXP-33 | `spec.md`, `schema/` and `plan.md` §8.6 agree; a zero-FX bank, a `providerParam` bank and a generator bank validate; docs no longer imply standard FX are mandatory. |
| [x] | T102 | Provider and capability manifest formats: `provider.json` for effect/source packages (ABI, stable id, version, content hash, channels, public params with labels/defaults) and `capabilities.json` for runtimes/preview (codecs, optional standard FX, provider ids). Versioned and hash-pinned; the bank never stores paths or binaries. | T101 | EXP-18, EXP-33, SD-22 | JSON schemas and examples cover an effect, a generator source, a zero-FX runtime and a preview registry; malformed or unhashed manifests are rejected. |
| [x] | T103 | Native provider SDK v1: C ABI plus C++ helper for effect providers (in→out) and source providers (create/process/set_param/destroy). Planar float32, block-based, deterministic seed, no allocation or locks in `process`. Source providers are one-shot action-event sources: no seek, no baking. | T102 | EXP-18, EXP-33 | SDK builds on Windows and macOS; a sample gain effect and a procedural donkey-call source pass a host harness. |
| [x] | T104 | Provider registry loader: scan explicit project/user provider directories at plugin instantiation (no hot reload), verify hashes, lazy-load only referenced libraries, probe the ABI, and report missing, unsupported or version-mismatched providers. The extension rescans on inspector open. | T103 | EXP-18, EXP-33, SD-22 | A valid package loads; bad hash, wrong ABI and missing provider are reported without crashing; a new provider requires plugin reinstantiation. |
| [x] | T105 | Runtime parameter metadata: canonical `SPROUT_PARAMS` on event/group (bank where applicable), round-trip and validation of public name, `min`/`max`/`defaultValue`, `property` vs `providerParam`, duplicate targets (PAR-7), and provider/parameter existence. No host parameter registration. | T101, T068 | PAR-1…PAR-11, PROP-1…PROP-3 | A parameter targeting a provider FX or generator round-trips; duplicate names/targets, bad ranges and unknown provider params are reported with exact keys. |
| [x] | T106 | Runtime Parameters authoring UX: event/group/bank context menu plus manager; Add wizard selects an actual target instance, a searchable public provider parameter, then public name/min/max/default; inline “Expose” in the Bank FX and generator editors; provider availability and missing-provider badges. | T104, T105, T084b | EXP-27, AC-53 | A designer exposes a provider parameter without editing JSON; the manager lists/edits/removes mappings and blocks duplicates; 10 providers × 54 params stays instance-first and searchable. |
| [x] | T107 | Export runtime parameters and requirements: write event/bank `parameters` with `property` or `providerParam`; emit a sibling `requirements.json` with standard FX and provider ids/versions/hashes; optional validation against a chosen target capability manifest. Export remains independent of the preview plugin. | T102, T105 | EXP-27, EXP-33 | A bank with provider FX and parameters exports; the requirements list matches; a missing target is reported only when a target profile is selected, and export works with preview absent. |
| [ ] | T108 | Source/generator provider (action events): add the `generator` layer, create one provider instance per trigger, expose provider parameters, pass a deterministic seed and retire finished voices. No timeline seek, playlist/scatter generator items or baking in v1. | T103, T104, T098 | LAY-2, EXP-18, EXP-24 | A procedural donkey-call fixture previews without the game engine; overlapping triggers have independent state; a missing source provider is reported, not crashed. |
| [~] | T109 | Capability profiles and conformance: media/codecs mandatory; optional standard-FX profile; provider profile. Update fixtures, the runner and T079. | T101, T102, T079 | CON-1…CON-4, FX-4 | CI runs zero-FX, standard-FX and provider configurations; a zero-FX adapter passes the media profile and unsupported FX is diagnosed, never silent. Runner/profile matrix landed; the native plugin adapter is T079. |
| [x] | T110 | Runtime profile discovery: scan `Sprout/runtime-profiles/*.json`, show a native dropdown with None, installed profiles and Choose file, persist the selection, and document the capability-manifest shape. | T107 | EXP-35 | Profiles appear in the menu by name, invalid files are marked, and export uses the selected profile. |

## P6d — Shared UI and runtime-FX policy

| | ID | Task | Deps | Requirements | Done when |
| :--- | :--- | :--- | :--- | :--- | :--- |
| [x] | T111 | Runtime-FX policy: fixed processing uses REAPER layer/track/item FX and bakes; standard/provider bank FX must be parameter-driven. Export warns for an event/group FX with no parameter target. Specced as EXP-38/39. | T100, T107 | EXP-31, EXP-32, EXP-38, EXP-39 | Docs state the rule; export reports an unparameterised bank FX as a warning; fixed FX can still be baked with REAPER FX. |
| [x] | T112 | Fold FX creation into the Runtime Parameters wizard: adding a standard/provider processor prompts for at least one exposed parameter. Standalone FX editors become advanced or are removed from the default menus. | T111, T106 | EXP-38, EXP-39 | A designer cannot create a hidden fixed bank FX without an explicit advanced choice; the normal path is parameter-first. |
| [x] | T113 | Shared web UI package: extract the preview HTML/CSS/JS and host message protocol into a shared `ui/` package used by the plugin and extension. Include design tokens for branding. | T100 | EXP-15, EXP-17 | Preview uses the shared assets; no provider-specific names or handler coupling in the UI. |
| [x] | T114 | Webview in the extension: host `choc::ui::WebView` (WebView2/WKWebView) in a modeless Sprout workspace/dock using the shared UI. Move bank/event/FX/parameter/profile/export editors into pages. | T113, T064 | EXP-1, EXP-15 | Windows and macOS: branded workspace; selection watcher resolves layers to their event/group and refreshes the active page; create bank/event actions moved out of the Extensions menu; Runtime Parameters, Standard FX, Event properties, Variation pool and Scatter properties pages implemented. All pages implemented; the macOS WKWebView resize path is wired through WM_SIZE and the dock resize timer. |
| [x] | T120 | Event retrigger cooldown: add `event.cooldownSec`, remove variation-pool/item cooldown, enforce FMOD-style trigger rejection in the reference runtime and Sprout Player, and add the Event properties workspace page. | T098, T114 | EVT-13 | Triggers inside the window are rejected and logged; pool cooldown is gone from schema, authoring and exports; docs and fixtures updated. |
| [x] | T121 | Bump the bank format to v2.0.0: update the schema `$id`, example and fixture `schemaVersion` values, export/preview writers, generated references and status docs. | T120 | BANK-2 | Every bank declares `schemaVersion: "2.0.0"`, the schema `$id` is `/v2/`, and reference/native runtimes agree. |
| [x] | T122 | Per-item gain: expose Gain in the Variation pool and Scatter pages, write it to item/take volume, carry `gainDb` in export/preview banks, and apply it in the reference runtime and Sprout Player alongside layer and per-spawn gain. | T120, T114 | LAY-4, PLA-7, SCT-4 | Each playlist and scatter item can be trimmed by its own gain; preview and reference agree. |
| [x] | T115 | Branding pass: shared logo, colour tokens, typography, icons and control styling across extension and preview plugin. | T113, T114 | DOC-1, DOC-4 | Extension and plugin use the same visual system and assets. |
| [ ] | T116 | Advanced fixed bus FX: explicit, visible engine-FX mode for fixed processing that must run after summing (e.g. group compressor). Never implicit; preview and export both show it. | T111 | EXP-38, EXP-39, GRP-4 | A fixed bus processor can be authored deliberately, is visible in preview, and is documented as the exception to the baked-fixed rule. |
| [x] | T119 | Event navigator and focus mode: workspace Event dropdown, collapse non-selected bank/event folders, mute tracks outside the selected event, open/select/scroll it, and restore the previous collapse/mute state via All events. | T114 | EXP-1, EXP-15 | Selecting an event focuses its folder, collapses others and auditions only that event in REAPER; All events restores the earlier layout and mutes; no project or track data is modified. |

## P6e — Named variation groups (post-v1)

| | ID | Task | Deps | Requirements | Done when |
| :--- | :--- | :--- | :--- | :--- | :--- |
| [ ] | T117 | Variation groups: add optional named groups to a playlist layer and a selector (event parameter or trigger argument) that chooses one group, with defined fallback, weight, cooldown and avoid-repeat semantics within the selected group. | T121, T105 | new PLA-*, PAR-*, EXP-39 | Spec, schema and plan agree; a bank with gravel/wood/metal groups and a selector validates; ungrouped playlists behave exactly as before. |
| [ ] | T118 | Variation-group runtime and authoring: reference-runtime and preview selection, export, REAPER variation-pool label/group editing, conformance fixtures and docs. | T117, T098 | new PLA-*, CON-2, EXP-39 | Preview and reference runtime choose the same group and variation; a designer can label groups and switch them without editing JSON; fixtures cover selection and fallback. |

## P7 — CsoundUnity adapter (post-v1 gate)

| | ID | Task | Deps | Requirements | Done when |
| :--- | :--- | :--- | :--- | :--- | :--- |
| [ ] | T087 | Implement `BankAdapter` in C# around CsoundUnity channels and voice pooling, including codec decoding and scatter spawns. | T057 | CON-3, EVT-5, BANK-10, SCT-* | Stub conformance run reports meaningful pass/fail. |
| [ ] | T088 | Define the `csound` extension block: `.csd` path, channel mapping, instrument names; ensure no core dependence. | T087 | EXT-1…EXT-5 | A bank with the block plays identically with it removed (verify). |
| [ ] | T089 | Pass all P4 fixtures in Unity; publish the adapter package on a tag. | T088 | G2, T7 | Fixture report attached to the release. |

---

## Suggested execution order

```
P0 ──▶ P1 ──▶ P2 ──┬──▶ P3 ──▶ P4 ──▶ P5
                   │        └──────────▶ P6 ──▶ P6b ──▶ P6c ──▶ P6d ──▶ P7
                   └──▶ (T032 CLI unblocks the exporter gate early)
```

Parallel opportunities once P2 is green:

- **Schema/docs lane:** T017, T021, T060, T062 (T062 waits on T012 only).
- **Runtime lane:** T035–T050 (T037 select, T038 scatter, T040 FX and T036 codecs are independent of
  the transport).
- **Native lane:** T064–T077 can start in parallel with P3, because the shared C++ model (T065) mirrors
  fixtures that already exist by then. Preview playback moved out of REAPER and is tracked in P6b.
- **Provider lane:** T101 → T102 → T103 → T104 → T108 can run alongside the P6b playback work;
  T105 → T106 is the authoring lane, and T107/T109 follow once manifests and parameters exist.
- **UI lane:** T111 → T112 is the runtime-FX policy; T113 → T114 → T115 extracts the shared web UI
  and moves the extension into the branded workspace. T114 can start on Windows once T113 lands.
- **Fixtures lane:** T051 asset synthesis can start as soon as the workspace exists; T052 protocol can
  be written against T048's design before the implementation lands.

## Blocking risks to watch in the task list

| Task | Watch for |
| :--- | :--- |
| T004 / T011 | Scatter's v1 status (Q24) and the gating semantic (Q25) decide whether T018, T038, T054 and T077 happen at all, and how `spawnRate` is applied. Confirm before P1 freezes. |
| T013 | Scope creep into "nice" fields (spatialisation, sends, zip) breaks D1 and invalidates fixtures. Use the SD table in plan §4 as the gate. |
| T018 | A third `oneOf` variant is the easiest place to break existing examples. Keep the audio/playlist examples in the test set. |
| T026 | Codec and gapless checks are easy to fake with extension sniffing. Sniff containers, and test with a deliberately mislabelled file. |
| T038 | Scatter determinism lives or dies on draw order and interval maths. Write AC-41 before the scheduler. |
| T044 | Crossfade plus edge fade is the most likely place for an audible defect fixtures miss; the click detector is not optional. |
| T065 | The shared C++ model is the only thing preventing preview/export drift. If it starts importing REAPER types, the whole strategy collapses. |
| T066 | The authoring layout is load-bearing for preview isolation and lane switching; changing it later changes every project. |
| T071 | Encoder availability differs by platform; never make the designer install a codec tool mid-export. |
| T082 | Bank membership is structural. Reparenting an event out of a bank, or into two, must fail export rather than silently drop it. |
| T085 | Atomic set export: a half-published set is worse than no export. Test by making one bank invalid and checking the others are untouched. |
| T077 / T095 | Realising a dense scatter can create thousands of voices/items. Cap the window and warn before realising. |
| T102 / T103 | A manifest can claim capabilities the binary does not have, and a native library is trusted code. Probe the ABI at load, verify hashes, and document that v1 has no sandbox. |
| T104 | No hot reload: a new provider requires plugin reinstantiation. Never load or unload a library from the audio thread, and rescans are UI-only. |
| T105 / T106 | Ten providers × 54 parameters must stay instance-first and searchable. Never show a flat list of every provider parameter, and do not register host automation for dynamically changing parameters. |
| T108 | Generator sources are action-only and non-seekable in v1. Do not quietly restart timeline generators mid-span, and do not add baking until the runtime path is proven. |
| T109 / T079 | Capability profiles must not make standard FX mandatory again. A zero-FX adapter must pass the media profile, and unsupported FX must be diagnosed rather than silently ignored. |
| T111 / T112 | Do not let a fixed bank FX remain implicit. Fixed processing must be baked with REAPER FX unless the user explicitly chooses the advanced bus mode (T116). |
| T113 / T114 | WebView2 is a Windows runtime dependency and WKWebView inside a REAPER dylib needs focus/window-lifecycle testing. The macOS host now compiles and links; verify focus, resize and teardown in REAPER. Keep assets offline and keep native menus as a fallback path. |
