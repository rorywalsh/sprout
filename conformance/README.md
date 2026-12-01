# Conformance fixtures

A fixture is a bundle plus a deterministic script and the observations it must produce.

```
conformance/fixtures/<case>/
├─ bank.json       # a normal bundle
├─ script.json     # seed, duration and timestamped operations
├─ expected.json   # ordered observation log
└─ audio/          # referenced assets
```

```sh
corepack pnpm conformance                  # run every fixture
corepack pnpm conformance -- --update      # regenerate expected.json from the reference runtime
```

The runner executes the **headless reference runtime** (`packages/player`), so fixtures test
selection, transport and parameter state without an audio device. The JSON-lines protocol for
external adapters (C++ preview, CsoundUnity) is still T052; until then the runner is
reference-only.

## Script operations

| `op` | Fields | Meaning |
| :--- | :--- | :--- |
| `trigger` | `event` | Fire an action event |
| `start` | `event`, `as` | Start a timeline and alias the instance |
| `jump` | `instance`, `segment` | Jump an aliased timeline |
| `stop` | `instance` | Stop an aliased timeline |
| `parameter` | `name`, `value` | Set a parameter |
| `advance` | — | Advance the clock to `at` (useful for loops/ends) |

Steps are executed in `at` order; `duration` is the final clock.

## Current fixtures

| Fixture | Covers |
| :--- | :--- |
| `action-shuffle` | Seeded shuffle order across three triggers |
| `timeline-loop` | Segment loop observation |
| `timeline-jump` | Host jump and destination entry |
