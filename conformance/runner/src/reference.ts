import type { Bank } from '@sprout/core'
import { createHeadlessRuntime, SUPPORTED_CODECS, SUPPORTED_FX_TYPES } from '@sprout/player'
import type { HeadlessRuntime, Observation } from '@sprout/player'

import { readAudioDurations } from './durations.js'
import type { AdapterCapabilities, AdapterLoadOptions, BankAdapter } from './adapter.js'

/**
 * The reference adapter: the headless Web Audio runtime, with no audio device.
 * It is the default implementation and the behaviour every other adapter is compared to.
 */
export function createReferenceAdapter(): BankAdapter {
  let runtime: HeadlessRuntime | undefined
  const aliases = new Map<string, string>()

  const current = (): HeadlessRuntime => {
    if (runtime === undefined) throw new Error('Adapter received a command before load().')
    return runtime
  }

  return {
    load(bank: Bank, options: AdapterLoadOptions): void {
      runtime = createHeadlessRuntime(bank, {
        seed: options.seed,
        durations: readAudioDurations(bank, options.bundle),
      })
      aliases.clear()
    },

    trigger(eventId: string, at: number, selectors?: Readonly<Record<string, string>>): void {
      const active = current()
      active.advance(at)
      active.trigger(eventId, at, selectors === undefined ? {} : { selectors })
    },

    startTimeline(eventId: string, at: number, instanceId: string): void {
      const active = current()
      active.advance(at)
      aliases.set(instanceId, active.startTimeline(eventId, at))
    },

    stop(instanceId: string, at: number): void {
      const active = current()
      active.advance(at)
      const id = aliases.get(instanceId)
      if (id !== undefined) active.stop(id)
    },

    gotoSegment(
      instanceId: string,
      segmentId: string,
      at: number,
      _options?: { readonly crossfadeSec?: number },
    ): void {
      const active = current()
      active.advance(at)
      const id = aliases.get(instanceId)
      // The headless runtime has no audio graph; crossfade is a Web Audio concern.
      if (id !== undefined) active.goto(id, segmentId, at)
    },

    setParameter(name: string, value: number, at: number): void {
      const active = current()
      active.advance(at)
      active.setParameter(name, value)
    },

    advance(to: number): void {
      current().advance(to)
    },

    capabilities(): AdapterCapabilities {
      return {
        codecs: [...SUPPORTED_CODECS],
        standardFx: [...SUPPORTED_FX_TYPES],
        providers: [],
      }
    },

    takeLog(): Observation[] {
      return [...current().log.entries]
    },
  }
}
