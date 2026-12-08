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
      readonly type: 'spawn_skipped'
      readonly at: number
      readonly layerId: string
      readonly itemId: string
      readonly reason: 'maxConcurrent'
    }
  | {
      readonly type: 'voice_start'
      readonly at: number
      readonly eventId: string
      readonly instanceId: string
      readonly layerId: string
      readonly itemId?: string
      /** Sampled layer randomisation for this voice (LAY-5); 0 when disabled. */
      readonly gainDb: number
      /** Sampled layer randomisation for this voice (LAY-5); 0 when disabled. */
      readonly pitchSemitones: number
    }
  | {
      readonly type: 'voice_stolen'
      readonly at: number
      readonly eventId: string
      readonly instanceId: string
      readonly victimInstanceId: string
      readonly policy: 'oldest' | 'newest' | 'quietest'
    }
  | {
      readonly type: 'diagnostic'
      readonly at: number
      readonly code: string
      readonly message: string
    }
  | { readonly type: 'cooldown_override'; readonly at: number; readonly layerId: string }
  | { readonly type: 'event_cooldown'; readonly at: number; readonly eventId: string }

export interface ObservationLog {
  readonly entries: readonly Observation[]
  record(observation: Observation): void
}

/** In-memory log used by tests and the headless runner. */
export function createObservationLog(): ObservationLog {
  const entries: Observation[] = []

  return {
    // Scatter spawns are recorded when a pass is planned but belong at their future
    // timeline position, so readers always see the log ordered by `at`. The sort is
    // stable, which keeps insertion order for observations that share a timestamp.
    get entries(): readonly Observation[] {
      return [...entries].sort((left, right) => left.at - right.at)
    },
    record(observation: Observation) {
      entries.push(observation)
    },
  }
}
