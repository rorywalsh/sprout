# Scheduling findings (T010)

Question T1 in `plan.md` §11: does the player need a worker with `SharedArrayBuffer` for exact
scheduling, or is a main-thread lookahead scheduler sufficient for v1?

## Decision

**Main-thread lookahead is sufficient for v1.** The worker path stays deferred.

## What the implementation does

- `createRuntime` keeps a 100 ms lookahead (`LOOKAHEAD` in `packages/player/src/runtime.ts`). A host
  calls `update(now)` regularly; the runtime schedules the next timeline pass before the current
  segment ends and never schedules audio from inside a tick's decode or I/O.
- Buffers are decoded once per path through the LRU-free promise cache in `audio/buffers.ts`; the
  scheduler only starts `AudioBufferSourceNode`s that already have buffers.
- Semantic decisions (variation picks, spawn schedules, segment transitions) happen at scheduling
  time on the virtual fixture clock, not from audio-callback timing. The headless runtime uses the
  same decision code with a virtual clock (`CON-2`, `CON-3`).
- Edge fades shape start/stop envelopes but never delay a scheduling decision (`EVT-12`).

## Evidence

- `conformance` fixtures are deterministic across runs and across adapters; the same seed produces
  the same logs (`AC-11`, `AC-41`).
- `packages/player/src/stress.test.ts` schedules 64 voices × 8 mixed WAV/Vorbis layers plus a
  20 spawns/s scatter layer and renders two seconds offline. On CI-class hardware it completes in
  roughly 0.6–1.3 s, leaving multiple times real-time headroom, with no graph growth across 2,000
  scheduler ticks.
- `packages/player/src/offline.test.ts` renders filter sweeps, group routing and hard switches through
  the real Web Audio graph, so scheduling decisions are exercised end to end (`AC-22`, `AC-29`,
  `AC-30`).

## When to revisit

Reconsider a worker only if adapter fixtures show jitter beyond one audio block, or if a host needs
sample-accurate UI feedback that the observation log cannot provide. Any change must keep the
headless decisions byte-identical, because the conformance suite compares those decisions, not
samples.
