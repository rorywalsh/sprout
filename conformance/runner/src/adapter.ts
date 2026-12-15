import type { Bank } from '@sprout/core'
import type { Observation } from '@sprout/player'

export interface AdapterCapabilities {
  /** Audio codecs the adapter can decode, by container/codec name (`wav`, `ogg`, …). */
  readonly codecs: readonly string[]
  /** Standard FX types the adapter can realise; empty for a zero-FX runtime. */
  readonly standardFx: readonly string[]
  /** Stable provider ids the adapter can realise. */
  readonly providers: readonly string[]
}

/** One capability profile from `conformance/profiles/`. */
export interface CapabilityProfile {
  readonly name: string
  readonly codecs: readonly string[]
  readonly standardFx: readonly string[]
  readonly providers: readonly string[]
}

export interface AdapterLoadOptions {
  readonly seed: number
  /**
   * Absolute path to the bundle directory. Out-of-process adapters need it to resolve
   * `audio/*` references; the in-process reference adapter ignores it.
   */
  readonly bundle: string
  /** Optional conformance profile, so an adapter can restrict itself to it. */
  readonly profile?: CapabilityProfile
}

/**
 * Narrow contract every runtime under test implements (plan.md §7.1).
 *
 * Time is the fixture's virtual clock in seconds. Every command receives `at`; an
 * implementation must advance its own clock to that instant before applying the command.
 * Observations are ordered by the time they were recorded and are only compared through
 * `takeLog()`, never as audio samples (CON-2).
 */
export interface BankAdapter {
  load(bank: Bank, options: AdapterLoadOptions): Promise<void> | void
  trigger(
    eventId: string,
    at: number,
    selectors?: Readonly<Record<string, string>>,
  ): Promise<void> | void
  startTimeline(eventId: string, at: number, instanceId: string): Promise<void> | void
  stop(instanceId: string, at: number): Promise<void> | void
  gotoSegment(
    instanceId: string,
    segmentId: string,
    at: number,
    options?: { readonly crossfadeSec?: number },
  ): Promise<void> | void
  setParameter(name: string, value: number, at: number): Promise<void> | void
  advance(to: number): Promise<void> | void
  capabilities(): Promise<AdapterCapabilities> | AdapterCapabilities
  /** Return the ordered observation log, finishing the run first if the adapter streams. */
  takeLog(): Promise<Observation[]> | Observation[]
}
