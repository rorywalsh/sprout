import type { Bank } from '@sprout/core'
import { describe, expect, it } from 'vitest'

import { createHeadlessRuntime } from './headless.js'

const actionBank: Bank = {
  schemaVersion: '1.0.0',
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
  schemaVersion: '1.0.0',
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

  it('logs every concurrent variation', () => {
    const concurrent: Bank = structuredClone(actionBank)
    concurrent.events[0]!.layers[0]!.playlist!.mode = 'concurrent'

    const runtime = createHeadlessRuntime(concurrent, { seed: 3 })
    runtime.trigger('evt_step', 0)

    const variations = runtime.log.entries.filter((entry) => entry.type === 'variation')
    expect(variations).toHaveLength(3)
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
