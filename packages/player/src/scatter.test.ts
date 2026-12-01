import type { Scatter } from '@sprout/core'
import { describe, expect, it } from 'vitest'

import { planScatter } from './scatter.js'
import type { ScatterConfig } from './scatter.js'

const scatter: Scatter = {
  items: [
    { id: 'a', audio: 'audio/a.ogg' },
    { id: 'b', audio: 'audio/b.ogg' },
  ],
  spawnRate: 10,
  spawnRateRandom: 0.3,
  maxConcurrent: 4,
  panSpread: 0.5,
  gainRandomDb: 4,
  pitchRandomSemitones: 2,
}

const config = (overrides: Partial<ScatterConfig> = {}): ScatterConfig => ({
  scatter,
  eventId: 'evt',
  layerId: 'lyr',
  pass: 0,
  baseSeed: 42,
  layerStart: 0,
  layerEnd: 2,
  entryTime: 0,
  spawnRate: 10,
  ...overrides,
})

describe('planScatter', () => {
  it('is deterministic for the same seed, pass and span', () => {
    expect(planScatter(config()).spawns).toEqual(planScatter(config()).spawns)
  })

  it('changes the schedule when the pass changes', () => {
    expect(planScatter(config({ pass: 0 })).spawns).not.toEqual(
      planScatter(config({ pass: 1 })).spawns,
    )
  })

  it('keeps spawns inside the layer span and after the entry point', () => {
    const plan = planScatter(config({ entryTime: 0.5 }))

    expect(plan.spawns.length).toBeGreaterThan(0)
    for (const spawn of plan.spawns) {
      expect(spawn.at).toBeGreaterThan(0.5)
      expect(spawn.at).toBeLessThan(2)
    }
  })

  it('produces no spawns when the rate is zero', () => {
    expect(planScatter(config({ spawnRate: 0 })).spawns).toEqual([])
  })

  it('honours maxSpawnCount', () => {
    const plan = planScatter(config({ scatter: { ...scatter, maxSpawnCount: 3 } }))

    expect(plan.spawns).toHaveLength(3)
  })

  it('keeps pan, gain and pitch inside their randomisation ranges', () => {
    for (const spawn of planScatter(config()).spawns) {
      expect(Math.abs(spawn.pan)).toBeLessThanOrEqual(0.5)
      expect(spawn.gainDb).toBeLessThanOrEqual(0)
      expect(spawn.gainDb).toBeGreaterThanOrEqual(-4)
      expect(Math.abs(spawn.pitchSemitones)).toBeLessThanOrEqual(2)
    }
  })

  it('selects from the pool', () => {
    for (const spawn of planScatter(config()).spawns) {
      expect(['a', 'b']).toContain(spawn.itemId)
    }
  })
})
