# Sprout

Sprout is an engine-agnostic interactive audio bank format and toolchain. A sound designer authors
events in REAPER; export produces a **bundle** — `bank.json` plus audio — that any conforming runtime
can play. Sprout ships a Web Audio reference runtime, a validator and a native REAPER extension
(authoring, preview, export).

A bank is a blueprint, not a player: the game never needs REAPER or Csound, only a small runtime
adapter.

## Documents

| File                        | Contents                                                         |
| :-------------------------- | :--------------------------------------------------------------- |
| [`spec.md`](./spec.md)      | Normative format, playback contract and acceptance criteria      |
| [`plan.md`](./plan.md)      | Architecture, schema decisions, milestones and risks             |
| [`tasks.md`](./tasks.md)    | Ordered work breakdown with requirement and acceptance references |

## Status

Working: the v1.0.0 schema (tag `schema-v1.0.0`), the validator, the Web Audio reference runtime,
the fixtures and the player demo. Not yet: the native REAPER extension, the conformance runner
protocol and the CsoundUnity adapter. `tasks.md` is the source of truth for what exists **and what
is next** (follow the first unchecked task); `plan.md` §10 gives the milestone exit criteria.

## Requirements

- Node 24 (see `.nvmrc`).
- pnpm 9, through corepack. Run `corepack enable pnpm` once, or prefix commands with `corepack`
  (`corepack pnpm install`). A global pnpm install is not required.

## Getting started

```sh
git clone https://github.com/rorywalsh/sprout.git
cd sprout
corepack pnpm install
corepack pnpm build
corepack pnpm test
```

Then try the player:

```sh
corepack pnpm demo
```

Open `http://localhost:5173/`, choose a fixture, press **Load**, then **Trigger** (action events) or
**Start** (timelines). Browsers require a click before audio can play. See
[`packages/README.md`](./packages/README.md) for the demo details and the package map.

Useful checks:

```sh
corepack pnpm lint
corepack pnpm format:check
corepack pnpm validate conformance/fixtures/action-footsteps
corepack pnpm conformance
```

## Validate a bundle

```sh
corepack pnpm validate path/to/bundle          # directory containing bank.json
corepack pnpm validate path/to/bundle --json   # machine-readable diagnostics
```

Validation covers structure, paths, audio and semantics — IDs, parameter targets, segment
geometry, envelopes, references and authoring warnings. Per-code failing fixtures land in T034.

## Browsing a bank

The showcase example is dense, so there is an offline tree viewer:

```sh
corepack pnpm viewer
```

That regenerates `tools/viewer/showcase.js` and `tools/viewer/schema.js` and prints the path to
`tools/viewer/index.html` — open it directly in a browser, no server required. It has a **Bank
example** / **Schema** switch: the bank view shows the showcase, the schema view shows the v1.0.0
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
| `reaper-ext/`            | Native C++ REAPER extension (authoring, preview, export)       |
| `docs/`                  | Designer guide, implementer guide and validation codes         |

## Licence

MIT. See [`LICENSE`](./LICENSE).
