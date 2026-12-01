import type { Bank, Event } from '@sprout/core'

import { createObservationLog } from './observe.js'
import type { ObservationLog } from './observe.js'
import { createRng } from './random.js'
import { initialSelectionState, selectVariations } from './select.js'
import type { SelectionState } from './select.js'
import { advanceTransport, createTransport, jumpTransport } from './transport.js'
import type { TransportEvent, TransportState } from './transport.js'

export interface HeadlessOptions {
  readonly seed?: number
}

interface TimelineInstance {
  readonly id: string
  readonly event: Event
  transport: TransportState
  readonly startedAt: number
}

export interface HeadlessRuntime {
  readonly log: ObservationLog
  /** Fire an action event; playlist variations are selected and logged. */
  trigger(eventId: string, at: number): void
  /** Start a timeline instance and return its id. */
  startTimeline(eventId: string, at: number): string
  /** Jump a timeline to another segment (spec.md JMP-1). */
  goto(instanceId: string, segmentId: string, at: number): void
  /** Advance all timelines to an absolute time. */
  advance(to: number): void
  stop(instanceId: string): void
  isRunning(instanceId: string): boolean
  setParameter(name: string, value: number): void
  parameter(name: string): number | undefined
}

const transportOf = (event: Event): TransportEvent => {
  if (event.duration === undefined || event.startSegmentId === undefined) {
    throw new Error(`Event "${event.id}" is missing timeline fields.`)
  }

  return {
    duration: event.duration,
    startSegmentId: event.startSegmentId,
    segments: event.segments ?? [],
  }
}

/**
 * Runtime core without audio. It owns selection, transport and the observation log,
 * so behaviour can be tested and compared before a Web Audio graph exists (T048).
 * Scatter scheduling and voices are layered on later; this runner handles action
 * selection and timeline navigation.
 */
export function createHeadlessRuntime(bank: Bank, options: HeadlessOptions = {}): HeadlessRuntime {
  const log = createObservationLog()
  const rng = createRng(options.seed ?? 0)
  const selection = new Map<string, SelectionState>()
  const instances = new Map<string, TimelineInstance>()
  const values = new Map<string, number>()

  for (const parameter of bank.parameters ?? []) values.set(parameter.name, parameter.defaultValue)
  for (const event of bank.events) {
    for (const parameter of event.parameters ?? []) {
      if (!values.has(parameter.name)) values.set(parameter.name, parameter.defaultValue)
    }
  }

  let actionCount = 0
  let timelineCount = 0

  const eventById = (eventId: string): Event | undefined =>
    bank.events.find((event) => event.id === eventId)

  const voiceStart = (
    at: number,
    eventId: string,
    instanceId: string,
    layerId: string,
    itemId?: string,
  ): void => {
    log.record(
      itemId === undefined
        ? { type: 'voice_start', at, eventId, instanceId, layerId }
        : { type: 'voice_start', at, eventId, instanceId, layerId, itemId },
    )
  }

  const trigger = (eventId: string, at: number): void => {
    const event = eventById(eventId)
    if (event === undefined || event.type !== 'action') return

    actionCount += 1
    const instanceId = `act_${actionCount}`

    for (const layer of event.layers) {
      if (layer.playlist !== undefined) {
        const key = `${eventId}/${layer.id}`
        const state = selection.get(key) ?? initialSelectionState
        const result = selectVariations(
          state,
          {
            items: layer.playlist.items,
            mode: layer.playlist.mode,
            avoidImmediateRepeat: layer.playlist.avoidImmediateRepeat,
            cooldownSec: layer.playlist.cooldownSec,
            now: at,
          },
          rng,
        )
        selection.set(key, result.state)

        for (const pick of result.picks) {
          log.record({ type: 'variation', at, layerId: layer.id, itemId: pick.id })
          voiceStart(at, eventId, instanceId, layer.id, pick.id)
        }
      } else if (layer.audio !== undefined) {
        voiceStart(at, eventId, instanceId, layer.id)
      }
    }
  }

  const startTimeline = (eventId: string, at: number): string => {
    const event = eventById(eventId)
    if (event === undefined || event.type !== 'timeline') {
      throw new Error(`Unknown timeline event "${eventId}".`)
    }

    timelineCount += 1
    const id = `tl_${timelineCount}`
    const step = createTransport(transportOf(event), at)
    instances.set(id, { id, event, transport: step.state, startedAt: at })

    for (const observation of step.observations) log.record(observation)
    return id
  }

  const goto = (instanceId: string, segmentId: string, at: number): void => {
    const instance = instances.get(instanceId)
    if (instance === undefined) return

    const step = jumpTransport(instance.transport, transportOf(instance.event), segmentId, at)
    instance.transport = step.state
    for (const observation of step.observations) log.record(observation)
  }

  const advance = (to: number): void => {
    for (const instance of instances.values()) {
      if (instance.transport.finished) continue

      const step = advanceTransport(instance.transport, transportOf(instance.event), to)
      instance.transport = step.state
      for (const observation of step.observations) log.record(observation)
    }
  }

  const stop = (instanceId: string): void => {
    instances.delete(instanceId)
  }

  const isRunning = (instanceId: string): boolean => {
    const instance = instances.get(instanceId)
    return instance !== undefined && !instance.transport.finished
  }

  const setParameter = (name: string, value: number): void => {
    if (!values.has(name)) return
    if (!Number.isFinite(value)) return
    values.set(name, value)
  }

  const parameter = (name: string): number | undefined => values.get(name)

  return {
    log,
    trigger,
    startTimeline,
    goto,
    advance,
    stop,
    isRunning,
    setParameter,
    parameter,
  }
}
