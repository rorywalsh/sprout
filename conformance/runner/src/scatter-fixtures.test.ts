import { readFileSync } from 'node:fs'
import { join } from 'node:path'
import { fileURLToPath } from 'node:url'

import type { Bank } from '@sprout/core'
import { createHeadlessRuntime } from '@sprout/player'
import type { Observation } from '@sprout/player'
import { describe, expect, it } from 'vitest'

import { readAudioDurations } from './durations.js'
import { runFixture } from './run.js'

const fixture = (name: string): string =>
  fileURLToPath(new URL(`../../fixtures/${name}`, import.meta.url))

type Spawn = Extract<Observation, { readonly type: 'spawn' }>
type SpawnSkipped = Extract<Observation, { readonly type: 'spawn_skipped' }>

const run = async (name: string): Promise<readonly Observation[]> =>
  (await runFixture(fixture(name))).actual

const spawns = (log: readonly Observation[]): Spawn[] =>
  log.filter((entry): entry is Spawn => entry.type === 'spawn')

const skipped = (log: readonly Observation[]): SpawnSkipped[] =>
  log.filter((entry): entry is SpawnSkipped => entry.type === 'spawn_skipped')

describe('scatter fixtures', () => {
  it('reproduces the spawn log for a fixed seed and changes it for another seed (AC-41)', async () => {
    const first = spawns(await run('scatter-seed'))
    const second = spawns(await run('scatter-seed'))

    expect(first.length).toBeGreaterThan(0)
    expect(second).toEqual(first)

    const directory = fixture('scatter-seed')
    const bank = JSON.parse(readFileSync(join(directory, 'bank.json'), 'utf8')) as Bank
    const runtime = createHeadlessRuntime(bank, {
      seed: 43,
      durations: readAudioDurations(bank, directory),
    })
    runtime.trigger('evt_scatter', 0)

    expect(spawns(runtime.log.entries)).not.toEqual(first)
  })

  it('enters mid-span without spawning before the entry point or past the end (AC-42)', async () => {
    const log = await run('scatter-mid-span')
    const times = spawns(log).map((spawn) => spawn.at)

    expect(times.length).toBeGreaterThan(0)
    for (const at of times) {
      expect(at).toBeGreaterThan(6.5)
      expect(at).toBeLessThan(8)
    }
  })

  it('never exceeds maxConcurrent and logs every skipped spawn (AC-43)', async () => {
    const log = await run('scatter-concurrency')
    const starts = spawns(log)
    const skips = skipped(log)

    expect(skips.length).toBeGreaterThan(0)
    expect(skips.every((entry) => entry.reason === 'maxConcurrent')).toBe(true)

    // Each tone is one second long, so count overlaps from the spawn times.
    const edges = [
      ...starts.map((spawn) => ({ at: spawn.at, delta: 1 })),
      ...starts.map((spawn) => ({ at: spawn.at + 1, delta: -1 })),
    ].sort((left, right) => left.at - right.at || left.delta - right.delta)

    let active = 0
    let peak = 0
    for (const edge of edges) {
      active += edge.delta
      peak = Math.max(peak, active)
    }

    expect(peak).toBe(4)
  })

  it('keeps every spawn pan inside panSpread (AC-45)', async () => {
    const pans = spawns(await run('scatter-pan-spread')).map((spawn) => spawn.pan)

    expect(pans).toHaveLength(100)
    for (const pan of pans) {
      expect(Math.abs(pan)).toBeLessThanOrEqual(0.5)
    }
    expect(Math.min(...pans)).toBeLessThan(-0.4)
    expect(Math.max(...pans)).toBeGreaterThan(0.4)
  })

  it('raises the spawn count as the spawnRate parameter rises, with zero at zero (AC-44)', async () => {
    const times = spawns(await run('scatter-rate-sweep')).map((spawn) => spawn.at)
    const windows = [0, 3, 6, 9].map(
      (start) => times.filter((at) => at >= start && at < start + 3).length,
    )

    expect(windows[0]).toBe(0)
    for (let index = 1; index < windows.length; index += 1) {
      expect(windows[index]!).toBeGreaterThan(windows[index - 1]!)
    }
  })
})
