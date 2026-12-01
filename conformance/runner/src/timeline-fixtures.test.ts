import { fileURLToPath } from 'node:url'

import type { Observation } from '@sprout/player'
import { describe, expect, it } from 'vitest'

import { runFixture } from './run.js'

const fixture = (name: string): string =>
  fileURLToPath(new URL(`../../fixtures/${name}`, import.meta.url))

type SegmentEnter = Extract<Observation, { readonly type: 'segment_enter' }>
type SegmentExit = Extract<Observation, { readonly type: 'segment_exit' }>
type SegmentLoop = Extract<Observation, { readonly type: 'segment_loop' }>
type Jump = Extract<Observation, { readonly type: 'jump' }>
type Diagnostic = Extract<Observation, { readonly type: 'diagnostic' }>
type TimelineEnd = Extract<Observation, { readonly type: 'timeline_end' }>

const run = async (name: string): Promise<readonly Observation[]> =>
  (await runFixture(fixture(name))).actual

const of = <T extends Observation>(log: readonly Observation[], type: T['type']): T[] =>
  log.filter((entry): entry is T => entry.type === type)

describe('timeline fixtures', () => {
  it('advances linearly into the next segment without a new voice (AC-18)', async () => {
    const log = await run('timeline-linear')

    expect(of<SegmentEnter>(log, 'segment_enter')).toEqual([
      { type: 'segment_enter', at: 0, segmentId: 'a' },
      { type: 'segment_enter', at: 8, segmentId: 'b' },
    ])
    expect(log.some((entry) => entry.type === 'voice_start')).toBe(false)
  })

  it('logs completion when the final segment ends (AC-20)', async () => {
    const log = await run('timeline-linear')

    expect(of<SegmentExit>(log, 'segment_exit')).toEqual([
      { type: 'segment_exit', at: 16, segmentId: 'b' },
    ])
    expect(of<TimelineEnd>(log, 'timeline_end')).toEqual([{ type: 'timeline_end', at: 16 }])
  })

  it('restarts the active segment when jumping to it (AC-23)', async () => {
    const log = await run('timeline-jump-restart')

    expect(of<Jump>(log, 'jump')).toEqual([{ type: 'jump', at: 1, from: 'a', to: 'a' }])
    expect(of<SegmentEnter>(log, 'segment_enter')[1]).toEqual({
      type: 'segment_enter',
      at: 1,
      segmentId: 'a',
    })
  })

  it('loops, jumps into a non-looping tail and then completes (AC-19, AC-20)', async () => {
    const log = await run('timeline-loop-tail')

    expect(of<SegmentLoop>(log, 'segment_loop')).toEqual([
      { type: 'segment_loop', at: 4.5, segmentId: 'a' },
    ])
    expect(of<Jump>(log, 'jump')).toEqual([{ type: 'jump', at: 5, from: 'a', to: 'b' }])
    expect(of<TimelineEnd>(log, 'timeline_end')).toEqual([{ type: 'timeline_end', at: 9 }])
    expect(log.at(-2)).toEqual({ type: 'segment_exit', at: 9, segmentId: 'b' })
  })

  it('switches hard at the jump time when crossfadeSec is zero (AC-22)', async () => {
    const log = await run('timeline-hard-switch')

    expect(of<Jump>(log, 'jump')).toEqual([{ type: 'jump', at: 1, from: 'a', to: 'b' }])
    expect(of<SegmentEnter>(log, 'segment_enter')[1]).toEqual({
      type: 'segment_enter',
      at: 1,
      segmentId: 'b',
    })
  })

  it('ignores an unknown jump, logs a diagnostic and keeps playing (AC-25)', async () => {
    const log = await run('timeline-unknown-jump')

    expect(of<Diagnostic>(log, 'diagnostic')).toEqual([
      {
        type: 'diagnostic',
        at: 1,
        code: 'JMP_UNKNOWN_SEGMENT',
        message: 'Unknown segment "ghost".',
      },
    ])
    expect(of<Jump>(log, 'jump')).toHaveLength(0)
    expect(of<SegmentEnter>(log, 'segment_enter').map((entry) => entry.segmentId)).toEqual([
      'a',
      'b',
    ])
    expect(of<TimelineEnd>(log, 'timeline_end')).toHaveLength(0)
  })
})
