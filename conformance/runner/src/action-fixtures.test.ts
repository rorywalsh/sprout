import { fileURLToPath } from 'node:url'

import type { Observation } from '@sprout/player'
import { describe, expect, it } from 'vitest'

import { runFixture } from './run.js'

const fixture = (name: string): string =>
  fileURLToPath(new URL(`../../fixtures/${name}`, import.meta.url))

type Variation = Extract<Observation, { readonly type: 'variation' }>
type VoiceStart = Extract<Observation, { readonly type: 'voice_start' }>
type VoiceStolen = Extract<Observation, { readonly type: 'voice_stolen' }>
type EventCooldown = Extract<Observation, { readonly type: 'event_cooldown' }>

const run = async (name: string): Promise<readonly Observation[]> =>
  (await runFixture(fixture(name))).actual

const of = <T extends Observation>(log: readonly Observation[], type: T['type']): T[] =>
  log.filter((entry): entry is T => entry.type === type)

describe('action fixtures', () => {
  it('deals a 4-item shuffle three times without consecutive repeats (AC-11)', async () => {
    const picks = of<Variation>(await run('action-shuffle-cycle'), 'variation').map(
      (entry) => entry.itemId,
    )

    expect(picks).toHaveLength(12)
    for (const item of ['a', 'b', 'c', 'd']) {
      expect(picks.filter((pick) => pick === item)).toHaveLength(3)
    }
    for (let index = 1; index < picks.length; index += 1) {
      expect(picks[index]).not.toBe(picks[index - 1])
    }
  })

  it('cycles round robin in declared order (AC-12)', async () => {
    const picks = of<Variation>(await run('action-round-robin'), 'variation').map(
      (entry) => entry.itemId,
    )

    expect(picks).toEqual(['a', 'b', 'c', 'a', 'b', 'c'])
  })

  it('logs every variation in concurrent mode (PLA-5)', async () => {
    const picks = of<Variation>(await run('action-concurrent'), 'variation').map(
      (entry) => entry.itemId,
    )

    expect(picks).toEqual(['a', 'b', 'c'])
  })

  it('favours the heavier item in random mode (PLA-7)', async () => {
    const picks = of<Variation>(await run('action-weights'), 'variation').map(
      (entry) => entry.itemId,
    )

    expect(picks.filter((pick) => pick === 'b').length).toBeGreaterThan(
      picks.filter((pick) => pick === 'a').length,
    )
  })

  it('samples layer randomisation inside its declared ranges (AC-13, LAY-5)', async () => {
    const starts = of<VoiceStart>(await run('action-random-gain'), 'voice_start')

    expect(starts).toHaveLength(100)
    for (const start of starts) {
      expect(start.gainDb).toBeGreaterThanOrEqual(-4)
      expect(start.gainDb).toBeLessThanOrEqual(0)
      expect(start.pitchSemitones).toBeGreaterThanOrEqual(-2)
      expect(start.pitchSemitones).toBeLessThanOrEqual(2)
    }
    expect(Math.min(...starts.map((start) => start.gainDb))).toBeLessThan(-3)
  })

  it('steals the oldest voice and logs it (AC-14)', async () => {
    const log = await run('action-steal-oldest')
    const starts = of<VoiceStart>(log, 'voice_start')
    const stolen = of<VoiceStolen>(log, 'voice_stolen')

    expect(starts.map((start) => start.instanceId)).toEqual(['act_1', 'act_2', 'act_3'])
    expect(stolen).toHaveLength(1)
    expect(stolen[0]!.victimInstanceId).toBe('act_1')
    expect(stolen[0]!.policy).toBe('oldest')
    expect(log.indexOf(stolen[0]!)).toBeLessThan(log.indexOf(starts[2]!))
  })

  it('rejects triggers at the voice limit without changing voices (AC-15)', async () => {
    const log = await run('action-steal-reject')

    expect(of<VoiceStart>(log, 'voice_start').map((start) => start.instanceId)).toEqual([
      'act_1',
      'act_2',
    ])
    expect(of<VoiceStolen>(log, 'voice_stolen')).toHaveLength(0)
  })

  it('selects named variation groups and falls back to the default group (AC-61, AC-62)', async () => {
    const log = await run('action-variation-groups')
    const picks = of<Variation>(log, 'variation').map((entry) => entry.itemId)

    expect(picks).toEqual(['concrete_a', 'gravel_a', 'gravel_b', 'gravel_a'])
    expect(log.filter((entry) => entry.type === 'diagnostic')).toMatchObject([
      { at: 3, code: 'PLA_GROUP_FALLBACK' },
    ])
  })

  it('rejects triggers inside the event cooldown (EVT-13, AC-16)', async () => {
    const log = await run('action-cooldown')
    const starts = of<VoiceStart>(log, 'voice_start')

    expect(starts.map((entry) => entry.at)).toEqual([0, 0.5])
    expect(of<EventCooldown>(log, 'event_cooldown').map((entry) => entry.at)).toEqual([
      0.1, 0.2, 0.3, 0.4, 0.6, 0.7, 0.8, 0.9,
    ])
  })
})
