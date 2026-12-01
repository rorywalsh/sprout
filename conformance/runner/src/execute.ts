import type { Bank } from '@sprout/core'
import { createHeadlessRuntime } from '@sprout/player'
import type { Observation } from '@sprout/player'

export type ScriptStep =
  | { readonly at: number; readonly op: 'trigger'; readonly event: string }
  | { readonly at: number; readonly op: 'start'; readonly event: string; readonly as: string }
  | {
      readonly at: number
      readonly op: 'jump'
      readonly instance: string
      readonly segment: string
    }
  | { readonly at: number; readonly op: 'stop'; readonly instance: string }
  | { readonly at: number; readonly op: 'parameter'; readonly name: string; readonly value: number }
  | { readonly at: number; readonly op: 'advance' }

export interface FixtureScript {
  readonly seed: number
  readonly duration: number
  readonly steps: readonly ScriptStep[]
}

/** Execute a fixture script against the headless reference runtime. */
export function executeScript(bank: Bank, script: FixtureScript): Observation[] {
  const runtime = createHeadlessRuntime(bank, { seed: script.seed })
  const aliases = new Map<string, string>()

  const ordered = script.steps
    .map((step, index) => ({ step, index }))
    .sort((left, right) => left.step.at - right.step.at || left.index - right.index)

  let clock = 0

  for (const { step } of ordered) {
    if (step.at < clock) throw new Error(`Script steps must be ordered by time (${step.at}).`)
    runtime.advance(step.at)
    clock = step.at

    switch (step.op) {
      case 'trigger':
        runtime.trigger(step.event, step.at)
        break
      case 'start':
        aliases.set(step.as, runtime.startTimeline(step.event, step.at))
        break
      case 'jump': {
        const instance = aliases.get(step.instance)
        if (instance === undefined) throw new Error(`Unknown instance "${step.instance}".`)
        runtime.goto(instance, step.segment, step.at)
        break
      }
      case 'stop': {
        const instance = aliases.get(step.instance)
        if (instance === undefined) throw new Error(`Unknown instance "${step.instance}".`)
        runtime.stop(instance)
        break
      }
      case 'parameter':
        runtime.setParameter(step.name, step.value)
        break
      case 'advance':
        break
    }
  }

  runtime.advance(Math.max(script.duration, clock))
  return [...runtime.log.entries]
}
