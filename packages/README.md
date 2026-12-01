# Packages

Five npm-style workspaces, one per layer of the system. The dependency arrows are strict and
deliberate: the schema is the contract, everything else is a consumer.

```mermaid
flowchart LR
    Schema["schema/<br/>JSON Schema + properties"]
    Core["@sprout/core<br/>types, paths, diagnostics"]
    Validator["@sprout/validator<br/>structural + semantic + audio checks"]
    Player["@sprout/player<br/>runtime, transport, selection, scatter"]
    Runner["@sprout/conformance-runner<br/>fixture execution"]
    Fixtures["tools/make-fixtures<br/>synthetic test audio"]

    Schema --> Validator
    Core --> Validator
    Core --> Player
    Validator --> Player
    Player --> Runner
    Fixtures --> Runner
```

## What each package is for

| Package | Owns | Does not own |
| :--- | :--- | :--- |
| `packages/core` | TypeScript view of the bank, bundle-path rules, JSON-pointer helpers, the `Diagnostic` shape | Any I/O, validation rules or audio |
| `packages/validator` | Bundle loading, ajv structural stage, semantic rules, audio probes, `sprout-validate` CLI | Playback, audio decoding, REAPER |
| `packages/player` | Playlist selection, cooldown, scatter scheduling, segment transport, envelopes, Web Audio graph | Authoring, schema validation (it consumes the validator only in the Node loader) |
| `conformance/runner` | Executing fixture bundles against an adapter and diffing observation logs | Owning fixture content |
| `tools/make-fixtures` | Deterministic synthetic WAV/Vorbis assets | Sourced content (that lives in `conformance/fixtures/`) |

## Two player entry points

`@sprout/player` is browser-safe: no `node:fs`, no ajv.

`@sprout/player/node` adds `loadBankFromDirectory`, which validates then loads a bundle using the
validator. Keep Node-only code behind this subpath so a browser bundle can import the runtime without
pulling in filesystem code.

## Where to make a change

| Change | Start here | Then run |
| :--- | :--- | :--- |
| New bank field or constraint | `schema/audio-bank.schema.json`, `schema/properties.json` | `pnpm schema:check`, `pnpm test` |
| New validation rule | `packages/validator/src/semantic.ts` or `audio.ts` | tests + `docs/validation-codes.md` |
| Playback behaviour | `packages/player/src/{select,scatter,transport}.ts` | `pnpm test` |
| Audio graph or FX | `packages/player/src/audio/` | tests with the fake context |
| A fixture or attribution | `conformance/fixtures/<case>/` | `pnpm validate <case>` |

## Running the demo

```sh
corepack pnpm demo
```

Builds the workspace, then serves the repository root at `http://localhost:5173/` (override with
`PORT`). The demo imports `packages/player/dist/index.js` directly — no bundler — and loads bundles
straight from `conformance/fixtures/`. Pick a bundle, press **Load**, then trigger actions or start
timelines and jump between segments. Browsers require a click before audio can start, which is why
loading is a button.

Served fixtures: gravel footsteps, gravel scatter, UI voice prompts, music stems and the voice phrase.
The page also renders every parameter as a slider, so you can test live bindings. The gravel scatter
bundle exposes a **Gravel Density** slider; because scatter passes are planned two seconds at a time,
density changes take effect on the next pass.

## Tests

`pnpm test` runs Vitest across the workspace. Player tests use a fake `AudioContext`
(`packages/player/src/testing/fake-context.ts`) that records connections, scheduled starts/stops and
parameter automation, so graph behaviour is asserted without a browser. The fake is test tooling, not
part of the runtime API.

## Conventions

- **Requirement IDs** from `spec.md` (`TRN-4`, `SCT-2`, …) are cited in code comments and tests. If a
  test asserts behaviour, it should name the requirement or acceptance criterion it covers.
- **No second source of truth.** The schema and `properties.json` are normative; player types mirror
  them, and a test fails if the property lists drift.
- **Determinism.** Anything random goes through `createRng`/`hashSeed` so fixtures can pin it.
