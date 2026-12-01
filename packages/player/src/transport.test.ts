import type { Segment } from '@sprout/core'
import { describe, expect, it } from 'vitest'

import { advanceTransport, createTransport, jumpTransport, transportPosition } from './transport.js'
import type { TransportEvent } from './transport.js'

const segment = (id: string, start: number, end: number, loop = false): Segment => ({
  id,
  name: id,
  start,
  end,
  loop,
})

const event = (segments: Segment[], startSegmentId: string, duration = 8): TransportEvent => ({
  duration,
  startSegmentId,
  segments,
})

describe('transport', () => {
  it('starts in the declared segment and reports it', () => {
    const step = createTransport(event([segment('a', 0, 4)], 'a'))

    expect(step.state.segmentId).toBe('a')
    expect(transportPosition(step.state, 0)).toBe(0)
    expect(step.observations).toEqual([{ type: 'segment_enter', at: 0, segmentId: 'a' }])
  })

  it('advances linearly into the next segment without a new pass', () => {
    const value = event([segment('a', 0, 4), segment('b', 4, 8)], 'a')
    const start = createTransport(value)
    const step = advanceTransport(start.state, value, 4.5)

    expect(step.state.segmentId).toBe('b')
    expect(transportPosition(step.state, 4.5)).toBeCloseTo(4.5)
    expect(step.state.pass).toBe(0)
    expect(step.observations).toEqual([{ type: 'segment_enter', at: 4.5, segmentId: 'b' }])
  })

  it('wraps a looping segment and increments the pass', () => {
    const value = event([segment('a', 0, 4, true)], 'a')
    const start = createTransport(value)
    const step = advanceTransport(start.state, value, 4.5)

    expect(step.state.segmentId).toBe('a')
    expect(step.state.pass).toBe(1)
    expect(transportPosition(step.state, 4.5)).toBeCloseTo(0.5)
    expect(step.observations).toEqual([{ type: 'segment_loop', at: 4.5, segmentId: 'a' }])
  })

  it('finishes at the end of the timeline', () => {
    const value = event([segment('a', 0, 4)], 'a')
    const start = createTransport(value)
    const step = advanceTransport(start.state, value, 4.5)

    expect(step.state.finished).toBe(true)
    expect(step.observations.map((observation) => observation.type)).toEqual([
      'segment_exit',
      'timeline_end',
    ])
  })

  it('passes through a gap with no current segment', () => {
    const value = event([segment('a', 0, 4), segment('b', 6, 8)], 'a')
    const start = createTransport(value)
    const inGap = advanceTransport(start.state, value, 4.5)

    expect(inGap.state.segmentId).toBeNull()
    expect(inGap.state.finished).toBe(false)
    expect(inGap.observations.map((observation) => observation.type)).toEqual(['segment_exit'])

    const entered = advanceTransport(inGap.state, value, 6.5)

    expect(entered.state.segmentId).toBe('b')
    expect(transportPosition(entered.state, 6.5)).toBeCloseTo(6.5)
  })

  it('jumps to another segment at its start and starts a new pass', () => {
    const value = event([segment('a', 0, 4), segment('b', 4, 8)], 'a')
    const start = createTransport(value)
    const step = jumpTransport(start.state, value, 'b', 2)

    expect(step.state.segmentId).toBe('b')
    expect(step.state.pass).toBe(1)
    expect(transportPosition(step.state, 2)).toBe(4)
    expect(step.observations.map((observation) => observation.type)).toEqual([
      'jump',
      'segment_enter',
    ])
  })

  it('rejects an unknown jump before any state changes (JMP-6)', () => {
    const value = event([segment('a', 0, 4)], 'a')
    const start = createTransport(value)
    const step = jumpTransport(start.state, value, 'ghost', 2)

    expect(step.state).toBe(start.state)
    expect(step.observations).toEqual([
      {
        type: 'diagnostic',
        at: 2,
        code: 'JMP_UNKNOWN_SEGMENT',
        message: 'Unknown segment "ghost".',
      },
    ])
  })

  it('applies a same-block jump before end-of-segment handling', () => {
    const value = event([segment('a', 0, 4, true), segment('b', 4, 8)], 'a')
    const start = createTransport(value)
    const jumped = jumpTransport(start.state, value, 'b', 3.99)
    const step = advanceTransport(jumped.state, value, 4.01)

    expect(step.observations).toEqual([])
    expect(step.state.segmentId).toBe('b')
    expect(transportPosition(step.state, 4.01)).toBeCloseTo(4.02)
  })

  it('seeks to the right position after several missed loops', () => {
    const value = event([segment('a', 0, 4, true)], 'a')
    const start = createTransport(value)
    const step = advanceTransport(start.state, value, 12.5)

    expect(step.state.segmentId).toBe('a')
    expect(step.state.pass).toBe(1)
    expect(transportPosition(step.state, 12.5)).toBeCloseTo(0.5)
  })

  it('restarts the current segment when jumping to it', () => {
    const value = event([segment('a', 0, 4)], 'a')
    const start = createTransport(value)
    const step = jumpTransport(start.state, value, 'a', 3)

    expect(transportPosition(step.state, 3)).toBe(0)
  })
})
