# Conformance adapter protocol

Version 1 · reference implementation: `conformance/runner/src/reference.ts` · stub:
`conformance/runner/test/adapters/echo-adapter.mjs`

A runtime joins the conformance suite by implementing one narrow adapter. The runner drives it with
a fixture script and compares the semantic observation log with `expected.json` (`CON-2`, `CON-3`).
Adapters may run in-process (TypeScript) or in a separate process over JSON-lines — the C++ preview
and future engine adapters use the process boundary.

## The TypeScript contract

```ts
interface BankAdapter {
  load(bank: Bank, options: { seed: number; bundle: string }): Promise<void> | void
  trigger(
    eventId: string,
    at: number,
    selectors?: Readonly<Record<string, string>>,
  ): Promise<void> | void
  startTimeline(eventId: string, at: number, instanceId: string): Promise<void> | void
  stop(instanceId: string, at: number): Promise<void> | void
  gotoSegment(
    instanceId: string,
    segmentId: string,
    at: number,
    options?: { crossfadeSec?: number },
  ): Promise<void> | void
  setParameter(name: string, value: number, at: number): Promise<void> | void
  advance(to: number): Promise<void> | void
  capabilities(): Promise<{
    codecs: string[]
    standardFx: string[]
    providers: string[]
  }> | {
    codecs: string[]
    standardFx: string[]
    providers: string[]
  }
  takeLog(): Promise<Observation[]> | Observation[]
}
```

Rules:

- `at` is the fixture's virtual clock in seconds. Every command must advance the adapter's clock to
  `at` before it takes effect. Never read wall-clock time.
- `instanceId` is the alias from `script.json` (`"as"`), so the runner can address a timeline the
  same way for every adapter.
- `takeLog()` returns observations ordered by `at`. A streaming adapter finishes and flushes here.
- `capabilities()` is declarative only; the runner does not skip fixtures based on it.
- `seed` fixes every random decision (variation picks, scatter draws). Same seed, same log.

## Process protocol

The runner spawns the adapter command and talks over stdin/stdout, one JSON object per line.

1. The adapter writes `{"type":"ready","protocol":1}` and then reads commands.
2. The runner sends one command at a time; each carries an `id`.
3. The adapter may write any number of `observation` lines, then replies to that `id` with `ack`
   (or `capabilities`/`done`). Observations are the ones that command produced, in order.
4. After `finish`/`done` the runner closes stdin; the adapter exits 0.

Diagnostics go to stderr. A non-zero exit, a malformed line, or an `error` message fails the fixture;
stderr is included in the runner's error.

### Commands (runner → adapter)

| `type` | Fields | Meaning |
| :--- | :--- | :--- |
| `load` | `id`, `bundle`, `bank`, `seed`, `profile?` | Absolute bundle directory, the parsed bank, the seed, and the optional capability profile |
| `trigger` | `id`, `event`, `at`, `selectors?` | Fire an action event, optionally with variation-group selector arguments |
| `start` | `id`, `event`, `instance`, `at` | Start a timeline under the script alias `instance` |
| `jump` | `id`, `instance`, `segment`, `at`, `crossfadeSec?` | Jump an aliased timeline |
| `stop` | `id`, `instance`, `at` | Stop an aliased timeline |
| `parameter` | `id`, `name`, `value`, `at` | Set a parameter |
| `advance` | `id`, `at` | Advance the clock without another operation |
| `capabilities` | `id` | Ask for `{ codecs, standardFx, providers }` |
| `finish` | `id` | Flush and end the run |

### Replies (adapter → runner)

| `type` | Fields | Meaning |
| :--- | :--- | :--- |
| `ready` | `protocol` | First line; must be protocol `1` |
| `observation` | `observation` | One entry of the observation log |
| `ack` | `id` | Command applied |
| `capabilities` | `id`, `codecs`, `standardFx`, `providers` | Reply to `capabilities` |
| `done` | `id` | Reply to `finish`; no more messages |
| `error` | `id?`, `message` | Fail the fixture |

## `script.json`

| Field | Type | Meaning |
| :--- | :--- | :--- |
| `seed` | number | Seed for every random decision |
| `duration` | number | Final clock, seconds |
| `steps` | array | Operations, executed in `at` order (stable for equal times) |

| `op` | Fields | Meaning |
| :--- | :--- | :--- |
| `trigger` | `event`, `selectors?` | Fire an action event, optionally with variation-group selector arguments |
| `start` | `event`, `as` | Start a timeline and alias the instance |
| `jump` | `instance`, `segment`, `crossfadeSec?` | Jump an aliased timeline |
| `stop` | `instance` | Stop an aliased timeline |
| `parameter` | `name`, `value` | Set a parameter |
| `advance` | — | Advance the clock to `at` |

## `expected.json`

An ordered JSON array of observations, compared field-for-field and in order. Times are seconds on
the fixture clock. The log is semantic, never audio samples (`CON-2`).

| `type` | Fields |
| :--- | :--- |
| `segment_enter` | `at`, `segmentId` |
| `segment_loop` | `at`, `segmentId` |
| `segment_exit` | `at`, `segmentId` |
| `timeline_end` | `at` |
| `jump` | `at`, `from`, `to` |
| `variation` | `at`, `layerId`, `itemId` |
| `spawn` | `at`, `layerId`, `itemId`, `pan`, `gainDb`, `pitchSemitones` |
| `spawn_skipped` | `at`, `layerId`, `itemId`, `reason` (`maxConcurrent`) |
| `voice_start` | `at`, `eventId`, `instanceId`, `layerId`, `itemId?`, `gainDb`, `pitchSemitones` |
| `voice_stolen` | `at`, `eventId`, `instanceId`, `victimInstanceId`, `policy` |
| `cooldown_override` | `at`, `layerId` (scatter item cooldown) |
| `event_cooldown` | `at`, `eventId` |
| `diagnostic` | `at`, `code`, `message` |

Semantic fixtures are reviewed by hand; `--update` exists to pin regressions, not to define expected
behaviour. `--update` always uses the reference adapter and is rejected together with `--adapter`.

## Running an adapter

```sh
pnpm conformance -- --adapter "./my-adapter --flag"
```

The whole string is spawned through a shell. The bundle path in `load` is absolute, so adapters can
open `audio/*` without knowing the working directory. To run one fixture directory, pass it first:

```sh
pnpm conformance -- conformance/fixtures/action-shuffle --adapter "node my-adapter.mjs"
```

## Minimal adapter

The minimum is a process that reads lines, applies the commands to its engine, and writes
observations. The stub in `conformance/runner/test/adapters/echo-adapter.mjs` replays a fixture's
expected log and is the shortest complete example; the reference adapter
(`conformance/runner/src/reference.ts`) shows how the headless runtime maps onto the contract.
