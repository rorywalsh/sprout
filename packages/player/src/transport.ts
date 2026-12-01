import type { Segment } from '@sprout/core'

import type { Observation } from './observe.js'

/** The parts of an event the transport needs (spec.md SEG-*). */
export interface TransportEvent {
  readonly duration: number
  readonly startSegmentId: string
  readonly segments: readonly Segment[]
}

/**
 * A segment playhead. `anchorPosition` and `anchorClock` define a linear position
 * function, so looping and gaps stay sample-consistent between ticks.
 */
export interface TransportState {
  readonly segmentId: string | null
  readonly anchorPosition: number
  readonly anchorClock: number
  readonly pass: number
  readonly finished: boolean
}

export interface TransportStep {
  readonly state: TransportState
  readonly observations: readonly Observation[]
}

/** Absolute timeline position in seconds at `clock` (voice time). */
export function transportPosition(state: TransportState, clock: number): number {
  return state.anchorPosition + (clock - state.anchorClock)
}

const segmentOf = (event: TransportEvent, id: string | null): Segment | undefined =>
  id === null ? undefined : event.segments.find((segment) => segment.id === id)

const enter = (
  segment: Segment,
  clock: number,
  position: number,
  pass: number,
  observations: readonly Observation[],
): TransportStep => ({
  state: {
    segmentId: segment.id,
    anchorPosition: segment.start,
    anchorClock: clock - Math.max(0, position - segment.start),
    pass,
    finished: false,
  },
  observations: [...observations, { type: 'segment_enter', at: clock, segmentId: segment.id }],
})

/** Start a timeline voice at its declared start segment (EVT-3). */
export function createTransport(event: TransportEvent, clock = 0): TransportStep {
  const segment = segmentOf(event, event.startSegmentId)

  if (segment === undefined) {
    return {
      state: {
        segmentId: null,
        anchorPosition: 0,
        anchorClock: clock,
        pass: 0,
        finished: true,
      },
      observations: [],
    }
  }

  return enter(segment, clock, segment.start, 0, [])
}

/**
 * Advance the playhead to `clock`, emitting segment entries, loops and completion.
 * Linear progression is a position change only; it never starts a new voice (SEG-6).
 */
export function advanceTransport(
  state: TransportState,
  event: TransportEvent,
  clock: number,
): TransportStep {
  if (state.finished) return { state, observations: [] }

  // Gap between segments: the playhead keeps moving until the next segment starts.
  if (state.segmentId === null) {
    const position = transportPosition(state, clock)
    const next = event.segments.find((segment) => segment.start > state.anchorPosition)

    if (next === undefined) {
      return {
        state: { ...state, finished: true },
        observations: [{ type: 'timeline_end', at: clock }],
      }
    }

    if (position < next.start) return { state, observations: [] }

    return enter(next, clock, position, state.pass, [])
  }

  const segment = segmentOf(event, state.segmentId)
  if (segment === undefined) {
    return { state: { ...state, finished: true }, observations: [] }
  }

  const position = transportPosition(state, clock)
  if (position < segment.end) return { state, observations: [] }

  if (segment.loop === true) {
    const length = segment.end - segment.start
    if (length <= 0) {
      return { state: { ...state, finished: true }, observations: [] }
    }

    const remainder = (position - segment.start) % length

    return {
      state: {
        ...state,
        anchorPosition: segment.start,
        anchorClock: clock - remainder,
        pass: state.pass + 1,
      },
      observations: [{ type: 'segment_loop', at: clock, segmentId: segment.id }],
    }
  }

  const observations: Observation[] = []
  const next = event.segments.find((candidate) => candidate.start >= segment.end)

  // Contiguous progression is just a position change: no exit is logged (SEG-6).
  if (next !== undefined && next.start <= position) {
    return enter(next, clock, position, state.pass, [])
  }

  observations.push({ type: 'segment_exit', at: clock, segmentId: segment.id })

  if (next === undefined) {
    return {
      state: {
        ...state,
        segmentId: null,
        anchorPosition: position,
        anchorClock: clock,
        finished: true,
      },
      observations: [...observations, { type: 'timeline_end', at: clock }],
    }
  }

  return {
    state: { ...state, segmentId: null, anchorPosition: position, anchorClock: clock },
    observations,
  }
}

/**
 * Jump to a segment at `clock`. The runtime crossfades voices; the transport only
 * moves the destination playhead to the segment start (JMP-5).
 */
export function jumpTransport(
  state: TransportState,
  event: TransportEvent,
  segmentId: string,
  clock: number,
): TransportStep {
  const segment = segmentOf(event, segmentId)
  if (segment === undefined) {
    // JMP-6: reject before any state changes, and tell the host why.
    return {
      state,
      observations: [
        {
          type: 'diagnostic',
          at: clock,
          code: 'JMP_UNKNOWN_SEGMENT',
          message: `Unknown segment "${segmentId}".`,
        },
      ],
    }
  }

  return {
    state: {
      segmentId: segment.id,
      anchorPosition: segment.start,
      anchorClock: clock,
      pass: state.pass + 1,
      finished: false,
    },
    observations: [
      { type: 'jump', at: clock, from: state.segmentId, to: segment.id },
      { type: 'segment_enter', at: clock, segmentId: segment.id },
    ],
  }
}

/** The segment currently under the playhead, if any. */
export function currentSegment(state: TransportState, event: TransportEvent): Segment | undefined {
  return segmentOf(event, state.segmentId)
}
