import type { Bank } from '@sprout/core'
import type { Observation } from '@sprout/player'

import type { BankAdapter, CapabilityProfile } from './adapter.js'

export type ScriptStep =
  | {
      readonly at: number
      readonly op: 'trigger'
      readonly event: string
      readonly selectors?: Readonly<Record<string, string>>
    }
  | { readonly at: number; readonly op: 'start'; readonly event: string; readonly as: string }
  | {
      readonly at: number
      readonly op: 'jump'
      readonly instance: string
      readonly segment: string
      readonly crossfadeSec?: number
    }
  | { readonly at: number; readonly op: 'stop'; readonly instance: string }
  | { readonly at: number; readonly op: 'parameter'; readonly name: string; readonly value: number }
  | { readonly at: number; readonly op: 'advance' }

export interface FixtureScript {
  readonly seed: number
  readonly duration: number
  readonly steps: readonly ScriptStep[]
}

export interface ExecuteOptions {
  /** Absolute path to the bundle directory, passed through to the adapter on load. */
  readonly bundle: string
  /** Optional conformance profile passed to the adapter. */
  readonly profile?: CapabilityProfile
}

/**
 * Execute a fixture script against any adapter. The script is the only place time appears:
 * steps run in `at` order, then the clock advances to `duration` (or the last step, if later).
 */
export async function executeScript(
  bank: Bank,
  script: FixtureScript,
  adapter: BankAdapter,
  options: ExecuteOptions,
): Promise<Observation[]> {
  await adapter.load(bank, {
    seed: script.seed,
    bundle: options.bundle,
    ...(options.profile === undefined ? {} : { profile: options.profile }),
  })

  const ordered = script.steps
    .map((step, index) => ({ step, index }))
    .sort((left, right) => left.step.at - right.step.at || left.index - right.index)

  let clock = 0

  for (const { step } of ordered) {
    if (step.at < clock) throw new Error(`Script steps must be ordered by time (${step.at}).`)
    clock = step.at

    switch (step.op) {
      case 'trigger':
        await adapter.trigger(step.event, step.at, 'selectors' in step ? step.selectors : undefined)
        break
      case 'start':
        await adapter.startTimeline(step.event, step.at, step.as)
        break
      case 'jump':
        await adapter.gotoSegment(
          step.instance,
          step.segment,
          step.at,
          step.crossfadeSec === undefined ? undefined : { crossfadeSec: step.crossfadeSec },
        )
        break
      case 'stop':
        await adapter.stop(step.instance, step.at)
        break
      case 'parameter':
        await adapter.setParameter(step.name, step.value, step.at)
        break
      case 'advance':
        await adapter.advance(step.at)
        break
    }
  }

  await adapter.advance(Math.max(script.duration, clock))
  return await adapter.takeLog()
}
