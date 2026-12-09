import type { Scatter } from '@sprout/core'

import { createRng, hashSeed } from './random.js'
import { initialSelectionState, selectVariations } from './select.js'
import type { SelectionState } from './select.js'

export interface ScatterConfig {
  readonly scatter: Scatter
  readonly eventId: string
  readonly layerId: string
  /** Increments on each loop or jump so a new pass gets a new schedule (SCT-2). */
  readonly pass: number
  readonly baseSeed: number
  readonly layerStart: number
  readonly layerEnd: number
  /** Where the voice entered; spawns before this are skipped (SCT-3). */
  readonly entryTime: number
  /** Effective rate from parameters; 0 silences the layer (SCT-8). */
  readonly spawnRate: number
}

export interface ScatterSpawn {
  readonly at: number
  readonly itemId: string
  readonly audio: string
  readonly pan: number
  readonly gainDb: number
  readonly pitchSemitones: number
}

export interface ScatterPlan {
  readonly spawns: readonly ScatterSpawn[]
  readonly state: SelectionState
  readonly cooldownOverridden: boolean
}

/**
 * Plan a deterministic spawn schedule for one layer pass. Spawns are timeline
 * positions, not wall-clock time, so a loop replays the same pattern.
 */
export function planScatter(
  config: ScatterConfig,
  previous: SelectionState = initialSelectionState,
): ScatterPlan {
  const { scatter } = config
  const start = Math.max(config.layerStart, config.entryTime)
  const end = config.layerEnd

  if (config.spawnRate <= 0 || start >= end || scatter.items.length === 0) {
    return { spawns: [], state: previous, cooldownOverridden: false }
  }

  const rng = createRng(hashSeed(config.baseSeed, config.eventId, config.layerId, config.pass))
  const interval = 1 / config.spawnRate
  const intervalJitter = scatter.spawnRateRandom ?? 0
  const maxCount = scatter.maxSpawnCount ?? 0
  const panSpread = scatter.panSpread ?? 0
  const gainRandomDb = scatter.gainRandomDb ?? 0
  const pitchRandom = scatter.pitchRandomSemitones ?? 0

  const spawns: ScatterSpawn[] = []
  let state = previous
  let overridden = false
  let time = start

  // Spawn times are exposed in fixtures, so keep them at microsecond resolution and
  // treat anything inside a nanosecond of the span end as outside it.
  const roundTime = (value: number): number => Math.round(value * 1_000_000) / 1_000_000

  while (maxCount === 0 || spawns.length < maxCount) {
    const jitter = (rng.next() * 2 - 1) * intervalJitter * interval
    time += Math.max(0.01, interval + jitter)
    if (time >= end - 1e-9) break

    const selection = selectVariations(
      state,
      {
        items: scatter.items,
        mode: 'random',
        avoidImmediateRepeat: scatter.avoidImmediateRepeat ?? true,
        cooldownSec: scatter.cooldownSec ?? 0,
        now: time,
      },
      rng,
    )

    state = selection.state
    overridden = overridden || selection.cooldownOverridden

    const item = selection.picks[0]
    if (item === undefined) break

    spawns.push({
      at: roundTime(time),
      itemId: item.id,
      audio: item.audio,
      pan: (rng.next() * 2 - 1) * panSpread,
      gainDb: (item.gainDb ?? 0) - rng.next() * gainRandomDb,
      pitchSemitones: (item.pitchSemitones ?? 0) + (rng.next() * 2 - 1) * pitchRandom,
    })
  }

  return { spawns, state, cooldownOverridden: overridden }
}
