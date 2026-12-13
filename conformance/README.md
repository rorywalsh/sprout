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
pnpm conformance                              # run every fixture against the reference runtime
pnpm conformance -- --update                  # regenerate expected.json from the reference runtime
pnpm conformance -- --adapter "node my-adapter.mjs"   # run every fixture against another adapter
pnpm fixtures:validate                        # validate every fixture bundle
```

By default the runner executes the **headless reference runtime** (`packages/player`), so fixtures
test selection, transport and parameter state without an audio device. Any other runtime joins over
the JSON-lines adapter protocol — the same suite is used for the C++ preview and CsoundUnity. The
contract, message reference and fixture formats are in [`PROTOCOL.md`](./PROTOCOL.md).

### Capability profiles

A profile is a `capabilities.json` manifest. `--profile` checks the bank's requirements against the
profile and the adapter's declared capabilities:

```sh
pnpm conformance -- --profile conformance/profiles/media.json
pnpm conformance -- --profile conformance/profiles/standard-fx.json
pnpm conformance -- --profile conformance/profiles/provider.json
```

- **media** has no standard FX or providers; FX/provider fixtures are skipped.
- **standard-fx** declares the full standard-FX table; FX fixtures run.
- **provider** is the provider configuration. Provider fixtures are added with provider adapters.
- A fixture outside the profile is skipped. A fixture inside the profile that the adapter cannot
  realise fails with an explicit diagnostic; unsupported FX/providers are never silently ignored.

`pnpm fixtures:validate` validates every bundle with the validator. Valid fixtures must load
cleanly; the intentionally failing bundles must fail with their documented code. Adding a new
failing bundle without classifying it in `conformance/runner/src/verify.ts` fails CI (T058).

## Script operations

| `op` | Fields | Meaning |
| :--- | :--- | :--- |
| `trigger` | `event` | Fire an action event |
| `start` | `event`, `as` | Start a timeline and alias the instance |
| `jump` | `instance`, `segment`, `crossfadeSec?` | Jump an aliased timeline |
| `stop` | `instance` | Stop an aliased timeline |
| `parameter` | `name`, `value` | Set a parameter |
| `advance` | — | Advance the clock to `at` (useful for loops/ends) |

Steps are executed in `at` order; `duration` is the final clock.

## Generating test audio

Fixtures that need known spectra or exact loop lengths use the deterministic generator in
`tools/make-fixtures` (48 kHz, 24-bit WAV plus Ogg Vorbis):

```sh
pnpm fixtures conformance/fixtures/<case>/audio
pnpm fixtures:check conformance/fixtures/<case>/audio   # fails if any byte differs
```

It writes five assets — a 1 kHz sine, a 100 Hz→8 kHz sweep, seeded stereo noise, an impulse and
an exactly-500-cycle loop tone — as `<name>.wav` and `<name>.ogg`. Encoding settings and the Ogg
serial number are pinned, so regenerating yields byte-identical files (T051, plan.md §7.3).

## Current fixtures

| Fixture | Covers |
| :--- | :--- |
| `action-shuffle` | Seeded shuffle order across three triggers |
| `action-shuffle-cycle` | 4-item shuffle over 12 triggers: 3 each, no boundary repeats (`AC-11`) |
| `action-round-robin` | Declared-order cycling (`AC-12`) |
| `action-weights` | Weighted random selection (`PLA-7`) |
| `action-concurrent` | Every item starts together (`PLA-5`) |
| `action-random-gain` | 100 triggers sampling `gainRandomDb`/`pitchRandomSemitones` in range (`AC-13`, `LAY-5`) |
| `action-steal-oldest` | `maxVoices` with `oldest` logs a stolen voice (`AC-14`) |
| `action-steal-reject` | `reject` leaves sounding voices unchanged (`AC-15`) |
| `action-cooldown` | Event retrigger cooldown rejects triggers inside the window (`EVT-13`, `AC-16`) |
| `scatter-seed` | Fixed seed reproduces the spawn log; a different seed differs (`AC-41`) |
| `scatter-mid-span` | Entry at 6.5 s into a 5–8 s layer: no spawn before entry or past the end (`AC-42`) |
| `scatter-concurrency` | `maxConcurrent: 4` with 1 s spawns; every skipped spawn is logged (`AC-43`) |
| `scatter-pan-spread` | 100 spawns, all pans inside ±0.5 (`AC-45`) |
| `scatter-rate-sweep` | `spawnRate` 0 → 20 raises the spawn count; 0 is silent (`AC-44`) |
| `timeline-loop` | Segment loop observation |
| `timeline-jump` | Host jump and destination entry |
| `timeline-linear` | Linear progression into the next segment and completion (`AC-18`, `AC-20`) |
| `timeline-jump-restart` | Jumping to the active segment restarts it (`AC-23`) |
| `timeline-loop-tail` | Loop, then jump into a non-looping tail (`AC-19`, `AC-20`) |
| `timeline-hard-switch` | `crossfadeSec: 0` jump; edge fade is asserted in the runtime tests (`AC-22`) |
| `timeline-unknown-jump` | Unknown segment logs a diagnostic and playback continues (`AC-25`) |
| `standard-fx` | Group lowpass with a parameter target; skipped by the media profile and run by the standard-FX profile (`CON-5`, `CON-6`) |

Failing bundles live alongside the scripted cases and are exercised by the validator tests.
`conformance/fixtures/invalid/<CODE>/` holds one minimal bundle per documented diagnostic, each with a
`case.json` naming the expected code and severity. Regenerate them after changing a rule with:

```sh
pnpm fixtures:generate
pnpm fixtures:validate
```

`pnpm test` fails if a code in `docs/validation-codes.md` has no case (T034). The single exception is
`BANK_PATH_INVALID`, which the schema path pattern rejects before the semantic check; it is covered
directly in `packages/validator/src/audio-paths.test.ts`.
