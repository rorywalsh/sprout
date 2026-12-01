/** Semantic events the runtime emits; conformance compares these, not samples (CON-2). */
export type Observation =
  | { readonly type: 'segment_enter'; readonly at: number; readonly segmentId: string }
  | { readonly type: 'segment_loop'; readonly at: number; readonly segmentId: string }
  | { readonly type: 'segment_exit'; readonly at: number; readonly segmentId: string }
  | { readonly type: 'timeline_end'; readonly at: number }
  | {
      readonly type: 'jump'
      readonly at: number
      readonly from: string | null
      readonly to: string
    }
  | {
      readonly type: 'variation'
      readonly at: number
      readonly layerId: string
      readonly itemId: string
    }
  | {
      readonly type: 'spawn'
      readonly at: number
      readonly layerId: string
      readonly itemId: string
      readonly pan: number
      readonly gainDb: number
      readonly pitchSemitones: number
    }
  | {
      readonly type: 'voice_start'
      readonly at: number
      readonly eventId: string
      readonly instanceId: string
      readonly layerId: string
      readonly itemId?: string
    }
  | { readonly type: 'cooldown_override'; readonly at: number; readonly layerId: string }

export interface ObservationLog {
  readonly entries: readonly Observation[]
  record(observation: Observation): void
}

/** In-memory log used by tests and the headless runner. */
export function createObservationLog(): ObservationLog {
  const entries: Observation[] = []

  return {
    entries,
    record(observation: Observation) {
      entries.push(observation)
    },
  }
}
