import type { Bank } from '@sprout/core'
import { describe, expect, it } from 'vitest'

import { createHeadlessRuntime } from './headless.js'

const actionBank: Bank = {
  schemaVersion: '2.1.0',
  bankId: 'bank_action',
  name: 'Action',
  events: [
    {
      id: 'evt_step',
      name: 'Step',
      type: 'action',
      layers: [
        {
          id: 'lyr_step',
          playlist: {
            mode: 'shuffle',
            items: [
              { id: 'a', audio: 'audio/a.ogg' },
              { id: 'b', audio: 'audio/b.ogg' },
              { id: 'c', audio: 'audio/c.ogg' },
            ],
          },
        },
      ],
    },
  ],
}

const timelineBank: Bank = {
  schemaVersion: '2.1.0',
  bankId: 'bank_timeline',
  name: 'Timeline',
  events: [
    {
      id: 'evt_bed',
      name: 'Bed',
      type: 'timeline',
      duration: 8,
      startSegmentId: 'a',
      segments: [
        { id: 'a', name: 'A', start: 0, end: 4, loop: false },
        { id: 'b', name: 'B', start: 4, end: 8, loop: false },
      ],
      layers: [{ id: 'lyr_bed', audio: 'audio/bed.ogg' }],
    },
  ],
}

describe('headless runtime', () => {
  it('is deterministic for a fixed seed', () => {
    const first = createHeadlessRuntime(actionBank, { seed: 7 })
    const second = createHeadlessRuntime(actionBank, { seed: 7 })

    for (let index = 0; index < 4; index += 1) {
      first.trigger('evt_step', index)
      second.trigger('evt_step', index)
    }

    expect(first.log.entries).toEqual(second.log.entries)
  })

  it('logs variation picks and voice starts', () => {
    const runtime = createHeadlessRuntime(actionBank, { seed: 3 })

    runtime.trigger('evt_step', 0)

    expect(runtime.log.entries.map((entry) => entry.type)).toEqual(['variation', 'voice_start'])
  })

  it('rejects triggers inside the event cooldown', () => {
    const cooldownBank: Bank = structuredClone(actionBank)
    cooldownBank.events[0]!.cooldownSec = 0.5
    const runtime = createHeadlessRuntime(cooldownBank, { seed: 1 })

    expect(runtime.trigger('evt_step', 0)).toBe(true)
    expect(runtime.trigger('evt_step', 0.1)).toBe(false)
    expect(runtime.trigger('evt_step', 0.5)).toBe(true)

    const rejections = runtime.log.entries.filter((entry) => entry.type === 'event_cooldown')
    expect(rejections).toHaveLength(1)
  })

  it('selects named variation groups and keeps their state independent', () => {
    const grouped: Bank = structuredClone(actionBank)
    const playlist = grouped.events[0]!.layers[0]!.playlist!
    playlist.mode = 'round_robin'
    playlist.selector = 'surface'
    playlist.defaultGroup = 'gravel'
    playlist.items = [
      { id: 'gravel_a', audio: 'audio/a.ogg', group: 'gravel' },
      { id: 'gravel_b', audio: 'audio/b.ogg', group: 'gravel' },
      { id: 'concrete_a', audio: 'audio/c.ogg', group: 'concrete' },
      { id: 'concrete_b', audio: 'audio/c.ogg', group: 'concrete' },
    ]

    const runtime = createHeadlessRuntime(grouped, { seed: 3 })
    runtime.trigger('evt_step', 0, { selectors: { surface: 'concrete' } })
    runtime.trigger('evt_step', 1, { selectors: { surface: 'gravel' } })
    runtime.trigger('evt_step', 2, { selectors: { surface: 'concrete' } })
    runtime.trigger('evt_step', 3)
    runtime.trigger('evt_step', 4, { selectors: { surface: 'metal' } })

    const variations = runtime.log.entries.filter((entry) => entry.type === 'variation')
    expect(variations.map((entry) => entry.itemId)).toEqual([
      'concrete_a',
      'gravel_a',
      'concrete_b',
      'gravel_b',
      'gravel_a',
    ])
    const diagnostics = runtime.log.entries.filter((entry) => entry.type === 'diagnostic')
    expect(diagnostics).toMatchObject([{ code: 'PLA_GROUP_FALLBACK', at: 4 }])
  })

  it('logs every concurrent variation', () => {
    const concurrent: Bank = structuredClone(actionBank)
    concurrent.events[0]!.layers[0]!.playlist!.mode = 'concurrent'

    const runtime = createHeadlessRuntime(concurrent, { seed: 3 })
    runtime.trigger('evt_step', 0)

    const variations = runtime.log.entries.filter((entry) => entry.type === 'variation')
    expect(variations).toHaveLength(3)
  })

  it('steals the oldest voice and logs it', () => {
    const stealBank: Bank = structuredClone(actionBank)
    stealBank.events[0]!.maxVoices = 2
    stealBank.events[0]!.stealPolicy = 'oldest'

    const runtime = createHeadlessRuntime(stealBank, { seed: 3 })
    runtime.trigger('evt_step', 0)
    runtime.trigger('evt_step', 0.1)

    expect(runtime.trigger('evt_step', 0.2)).toBe(true)
    expect(runtime.log.entries.find((entry) => entry.type === 'voice_stolen')).toMatchObject({
      victimInstanceId: 'act_1',
      policy: 'oldest',
      instanceId: 'act_3',
    })
  })

  it.each([
    { policy: 'newest', victim: 'act_2' },
    { policy: 'quietest', victim: 'act_1' },
  ] as const)('honours the $policy steal policy', ({ policy, victim }) => {
    const stealBank: Bank = structuredClone(actionBank)
    stealBank.events[0]!.maxVoices = 2
    stealBank.events[0]!.stealPolicy = policy

    const runtime = createHeadlessRuntime(stealBank, { seed: 3 })
    runtime.trigger('evt_step', 0)
    runtime.trigger('evt_step', 0.1)
    runtime.trigger('evt_step', 0.2)

    expect(runtime.log.entries.find((entry) => entry.type === 'voice_stolen')).toMatchObject({
      policy,
      victimInstanceId: victim,
    })
  })

  it('rejects at the voice limit without changing sounding voices', () => {
    const rejectBank: Bank = structuredClone(actionBank)
    rejectBank.events[0]!.maxVoices = 2
    rejectBank.events[0]!.stealPolicy = 'reject'

    const runtime = createHeadlessRuntime(rejectBank, { seed: 3 })
    runtime.trigger('evt_step', 0)
    runtime.trigger('evt_step', 0.1)

    expect(runtime.trigger('evt_step', 0.2)).toBe(false)
    expect(runtime.log.entries.filter((entry) => entry.type === 'voice_start')).toHaveLength(2)
    expect(runtime.log.entries.some((entry) => entry.type === 'voice_stolen')).toBe(false)
  })

  it('moves a timeline through segments and jumps', () => {
    const runtime = createHeadlessRuntime(timelineBank, { seed: 1 })
    const id = runtime.startTimeline('evt_bed', 0)

    expect(runtime.log.entries).toEqual([{ type: 'segment_enter', at: 0, segmentId: 'a' }])

    runtime.advance(4.5)
    expect(runtime.log.entries.at(-1)).toEqual({ type: 'segment_enter', at: 4.5, segmentId: 'b' })

    runtime.goto(id, 'a', 5)
    expect(runtime.log.entries.at(-2)).toEqual({ type: 'jump', at: 5, from: 'b', to: 'a' })
    expect(runtime.log.entries.at(-1)).toEqual({ type: 'segment_enter', at: 5, segmentId: 'a' })
  })

  it('stops a timeline without further observations', () => {
    const runtime = createHeadlessRuntime(timelineBank, { seed: 1 })
    const id = runtime.startTimeline('evt_bed', 0)

    runtime.stop(id)
    runtime.advance(4.5)

    expect(runtime.isRunning(id)).toBe(false)
    expect(runtime.log.entries).toHaveLength(1)
  })

  it('stores known parameters and ignores unknown names', () => {
    const bankWithParameter: Bank = {
      ...timelineBank,
      parameters: [{ id: 'p', name: 'intensity', defaultValue: 0.25, min: 0, max: 1 }],
    }
    const runtime = createHeadlessRuntime(bankWithParameter)

    runtime.setParameter('intensity', 0.75)
    runtime.setParameter('missing', 1)

    expect(runtime.parameter('intensity')).toBe(0.75)
    expect(runtime.parameter('missing')).toBeUndefined()
  })
})
