# Sprout

Sprout is an engine-agnostic interactive audio bank format and toolchain. A sound designer authors
events in REAPER; export produces a **bundle** — `bank.json` plus audio — that any conforming runtime
can play. Sprout ships a Web Audio reference runtime, a validator and a native REAPER extension
(authoring, inspection, export).

A bank is a blueprint, not a player: the game never needs REAPER, only a small runtime
adapter.

## Documents

| File                        | Contents                                                         |
| :-------------------------- | :--------------------------------------------------------------- |
| [`spec.md`](./spec.md)      | Normative format, playback contract and acceptance criteria      |
| [`plan.md`](./plan.md)      | Architecture, schema decisions, milestones and risks             |
| [`tasks.md`](./tasks.md)    | Ordered work breakdown with requirement and acceptance references |

## Status

Working: the v2.1.0 schema (v2.0.0 tag `schema-v2.0.0`), the validator, the Web Audio reference runtime,
the player demo, the conformance runner with its adapter protocol, the native REAPER extension
with authoring, inspection and multi-bank export, and the native provider SDK under `sdk/`. The
Sprout Player plugin in `preview/` (CLAP/VST3/AU via Lattice) is now the audition runtime: **Sprout: Preview in Sprout Player** writes
an atomic session, opens the plugin and auditions the selected event without manual path entry. It
currently supports WAV and Ogg Vorbis timeline and action events with multi-layer mixing, grouped
standard/provider FX, runtime parameter sliders, variation-pool selection including named variation
groups selected by trigger argument, and scatter layers;
generator sources and native conformance are the next milestones (T108–T110, T079). The external designer trial (T081) and the
CsoundUnity adapter (P7) remain outstanding.
`tasks.md` is the source of truth for what exists **and what is next** (follow the first unchecked
task); `plan.md` §10 gives the milestone exit criteria.

## Requirements

- Node 24 (see `.nvmrc`). Node 25 and later also work, but no longer bundle Corepack — see below.
- pnpm 9.15.0, pinned by the `packageManager` field in `package.json`. A global pnpm install is not
  required: Corepack downloads the pinned version on demand.

Node 24 and earlier ship with Corepack, so `corepack` is already on your `PATH`. Node 25 and later
do not, so install it once with npm first:

```sh
npm install -g corepack   # Node 25+ only; Node 24 already includes it
corepack enable pnpm
```

The examples below assume `pnpm` is available after that step. If you would rather not use Corepack,
substitute `npx pnpm@9.15.0` for `pnpm` in any command.

## Getting started

```sh
git clone https://github.com/rorywalsh/sprout.git
cd sprout
npm install -g corepack   # Node 25+ only; Node 24 already includes it
corepack enable pnpm
pnpm install
pnpm build
pnpm test
```

Then try the player:

```sh
pnpm demo
```

Open `http://localhost:5173/`, choose a fixture, press **Load**, then **Trigger** (action events) or
**Start** (timelines). Browsers require a click before audio can play. See
[`packages/README.md`](./packages/README.md) for the demo details and the package map.

To try the REAPER front-end, build and install the extension as described in
[`reaper-ext/README.md`](./reaper-ext/README.md). Create a bank, add events and layers in the
REAPER timeline, then run **Sprout: Export banks...** to write one self-contained bundle per bank
under the destination root. To audition inside REAPER, select a track inside an event and run
**Sprout: Preview in Sprout Player**; the extension opens the plugin and loads the current event
automatically.

Useful checks:

```sh
pnpm lint
pnpm format:check
pnpm validate conformance/fixtures/action-footsteps
pnpm fixtures:validate
pnpm docs:check
pnpm conformance
pnpm stress
```

`pnpm stress` renders 64 voices × 8 mixed WAV/Vorbis layers with a high-rate scatter layer in an
offline context and checks the graph does not grow during scheduler ticks.

## Validate a bundle

```sh
pnpm validate path/to/bundle          # directory containing bank.json
pnpm validate path/to/bundle --json   # machine-readable diagnostics
```

Validation covers structure, paths, audio and semantics — IDs, parameter targets, segment
geometry, envelopes, references and authoring warnings. Per-code failing fixtures land in T034.

## Browsing a bank

The showcase example is dense, so there is an offline tree viewer:

```sh
pnpm viewer
```

That regenerates `tools/viewer/showcase.js` and `tools/viewer/schema.js` and prints the path to
`tools/viewer/index.html` — open it directly in a browser, no server required. It has a **Bank
example** / **Schema** switch: the bank view shows the showcase, the schema view shows the v2.1.0
contract and its `$defs`. Both support filtering by key or value, copying JSON pointers, and dragging
any exported `bank.json` or JSON Schema onto the page. `pnpm viewer:check` fails CI if either embedded
document is stale.

## Layout

| Path                     | Purpose                                                       |
| :----------------------- | :------------------------------------------------------------ |
| `schema/`                | Canonical JSON Schema, property vocabulary and examples        |
| `packages/core/`         | Shared types, diagnostics and bank model                       |
| `packages/validator/`    | Structural + semantic validation and the CLI                   |
| `packages/player/`       | Web Audio reference runtime and observation log                |
| `conformance/`           | Fixture bundles, expected observations and the runner          |
| `tools/make-fixtures/`   | Deterministic test-audio synthesis                             |
| `reaper-ext/`            | Native C++ REAPER extension (authoring, inspection, export)    |
| `preview/`               | Sprout Player plugin (Lattice: CLAP/VST3/AU + webview UI)     |
| `sdk/`                   | Native provider SDK (C ABI, C++ helper, examples and harness)  |
| `ui/`                    | Shared Sprout web UI and branded workspace assets              |
| `docs/`                  | Designer guide, implementer guide, property reference and codes |

## Licence

MIT. See [`LICENSE`](./LICENSE).
