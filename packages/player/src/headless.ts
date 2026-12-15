import type { Bank, Event, Layer, Parameter, Segment } from '@sprout/core'

import { evaluateEnvelope } from './envelope.js'
import { createObservationLog } from './observe.js'
import type { ObservationLog } from './observe.js'
import { createRng, hashSeed } from './random.js'
import { planScatter } from './scatter.js'
import {
  initialSelectionState,
  resolvePlaylistItems,
  selectionStateKey,
  selectVariations,
} from './select.js'
import type { SelectionState, SelectorArguments } from './select.js'
import { advanceTransport, createTransport, jumpTransport } from './transport.js'
import type { TransportEvent, TransportState } from './transport.js'

export interface HeadlessOptions {
  readonly seed?: number
  /**
   * Audio durations in seconds keyed by bundle-relative path. Scatter uses them to
   * model overlapping spawns for `maxConcurrent`; unknown paths are treated as zero.
   */
  readonly durations?: Readonly<Record<string, number>>
}

interface TimelineInstance {
  readonly id: string
  readonly event: Event
  transport: TransportState
  readonly startedAt: number
  /** Increments on every segment entry so each pass gets a fresh scatter schedule. */
  pass: number
}

interface ActionVoice {
  readonly eventId: string
  readonly startedAt: number
}

export interface TriggerOptions {
  /** Named selector arguments for playlist variation groups (PLA-8, PLA-9). */
  readonly selectors?: SelectorArguments
}

export interface HeadlessRuntime {
  readonly log: ObservationLog
  /** Fire an action event; playlist variations are selected and logged. */
  trigger(eventId: string, at: number, options?: TriggerOptions): boolean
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
  const seed = options.seed ?? 0
  const durations = options.durations ?? {}
  const rng = createRng(seed)
  const selection = new Map<string, SelectionState>()
  const instances = new Map<string, TimelineInstance>()
  // Headless action voices have no decoded duration, so they remain active until stolen or
  // the run ends. Fixtures that exercise stealing trigger rapidly; others raise maxVoices.
  const actions = new Map<string, ActionVoice>()
  const values = new Map<string, number>()
  const eventCooldowns = new Map<string, number>()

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

  const spawnRateFor = (event: Event, layer: Layer, elapsed: number): number => {
    const parameters = new Map<string, Parameter>()
    for (const parameter of bank.parameters ?? []) parameters.set(parameter.name, parameter)
    for (const parameter of event.parameters ?? []) parameters.set(parameter.name, parameter)

    for (const parameter of parameters.values()) {
      const target = parameter.target
      if (
        target?.scope !== 'layer' ||
        target.layerId !== layer.id ||
        target.property !== 'spawnRate'
      ) {
        continue
      }

      const raw = values.get(parameter.name) ?? parameter.defaultValue
      const envelope = parameter.envelope
      const value = envelope?.enabled === true ? evaluateEnvelope(envelope, elapsed) : raw

      return Math.max(0, value)
    }

    return layer.scatter?.spawnRate ?? 4
  }

  interface ScatterPass {
    readonly event: Event
    readonly layer: Layer
    /** Wall-clock time corresponding to `entryPosition`. */
    readonly now: number
    /** Event-timeline position where this pass enters. */
    readonly entryPosition: number
    /** Event-timeline end of this pass (segment end or layer end). */
    readonly passEnd: number
    readonly pass: number
    readonly elapsed: number
  }

  const scheduleScatter = (pass: ScatterPass): void => {
    const scatter = pass.layer.scatter
    if (scatter === undefined) return

    const layerStart = pass.layer.startTime ?? 0
    const layerEnd = Math.min(
      layerStart + (pass.layer.duration ?? pass.passEnd - layerStart),
      pass.passEnd,
    )
    const entryTime = Math.max(layerStart, pass.entryPosition)
    if (entryTime >= layerEnd) return

    const key = `${pass.event.id}/${pass.layer.id}`
    const plan = planScatter(
      {
        scatter,
        eventId: pass.event.id,
        layerId: pass.layer.id,
        pass: pass.pass,
        baseSeed: seed,
        layerStart,
        layerEnd,
        entryTime,
        spawnRate: spawnRateFor(pass.event, pass.layer, pass.elapsed),
      },
      selection.get(key) ?? initialSelectionState,
    )
    selection.set(key, plan.state)

    const maxConcurrent = scatter.maxConcurrent ?? 8
    let activeUntil: number[] = []

    for (const spawn of plan.spawns) {
      const wallAt = pass.now + (spawn.at - pass.entryPosition)
      const duration = durations[spawn.audio] ?? 0
      activeUntil = activeUntil.filter((end) => end > spawn.at)

      if (duration > 0 && activeUntil.length >= maxConcurrent) {
        log.record({
          type: 'spawn_skipped',
          at: wallAt,
          layerId: pass.layer.id,
          itemId: spawn.itemId,
          reason: 'maxConcurrent',
        })
        continue
      }

      log.record({
        type: 'spawn',
        at: wallAt,
        layerId: pass.layer.id,
        itemId: spawn.itemId,
        pan: spawn.pan,
        gainDb: spawn.gainDb,
        pitchSemitones: spawn.pitchSemitones,
      })

      if (duration > 0) activeUntil.push(spawn.at + duration)
    }
  }

  const segmentById = (event: Event, segmentId: string | null): Segment | undefined =>
    segmentId === null
      ? undefined
      : (event.segments ?? []).find((segment) => segment.id === segmentId)

  const scheduleSegmentScatter = (
    instance: TimelineInstance,
    segment: Segment,
    now: number,
    pass: number,
  ): void => {
    for (const layer of instance.event.layers) {
      if (layer.scatter === undefined) continue

      scheduleScatter({
        event: instance.event,
        layer,
        now,
        entryPosition: segment.start,
        passEnd: segment.end,
        pass,
        elapsed: Math.max(0, now - instance.startedAt),
      })
    }
  }

  const voiceStart = (
    at: number,
    eventId: string,
    instanceId: string,
    layerId: string,
    gainDb: number,
    pitchSemitones: number,
    itemId?: string,
  ): void => {
    log.record(
      itemId === undefined
        ? { type: 'voice_start', at, eventId, instanceId, layerId, gainDb, pitchSemitones }
        : {
            type: 'voice_start',
            at,
            eventId,
            instanceId,
            layerId,
            itemId,
            gainDb,
            pitchSemitones,
          },
    )
  }

  const trigger = (eventId: string, at: number, options: TriggerOptions = {}): boolean => {
    const event = eventById(eventId)
    if (event === undefined || event.type !== 'action') return false

    const cooldown = event.cooldownSec ?? 0
    const lastStart = eventCooldowns.get(eventId)
    if (cooldown > 0 && lastStart !== undefined && at - lastStart < cooldown) {
      log.record({ type: 'event_cooldown', at, eventId })
      return false
    }

    const limit = event.maxVoices ?? 8
    const policy = event.stealPolicy ?? 'oldest'
    const active = [...actions.entries()].filter(([, voice]) => voice.eventId === eventId)

    let victim: string | undefined
    let stolenBy: 'oldest' | 'newest' | 'quietest' | undefined

    if (active.length >= limit) {
      if (policy === 'reject') return false

      stolenBy = policy
      const [victimId] = active.reduce((best, current) => {
        if (policy === 'newest') return current[1].startedAt >= best[1].startedAt ? current : best
        return current[1].startedAt < best[1].startedAt ? current : best
      })

      victim = victimId
      actions.delete(victimId)
    }

    eventCooldowns.set(eventId, at)
    actionCount += 1
    const instanceId = `act_${actionCount}`
    actions.set(instanceId, { eventId, startedAt: at })

    if (victim !== undefined && stolenBy !== undefined) {
      log.record({
        type: 'voice_stolen',
        at,
        eventId,
        instanceId,
        victimInstanceId: victim,
        policy: stolenBy,
      })
    }

    // Per-voice randomisation uses its own stream so selection stays seed-stable (LAY-5).
    const layerRng = createRng(hashSeed(seed, eventId, instanceId))
    const actionPass = actionCount - 1

    for (const layer of event.layers) {
      const gainRandom = layer.gainRandomDb ?? 0
      const pitchRandom = layer.pitchRandomSemitones ?? 0
      const gainDb = gainRandom > 0 ? -layerRng.next() * gainRandom : 0
      const pitchSemitones = pitchRandom > 0 ? (layerRng.next() * 2 - 1) * pitchRandom : 0

      if (layer.playlist !== undefined) {
        const resolved = resolvePlaylistItems(layer.playlist, options.selectors)
        if (resolved.fallbackFrom !== undefined) {
          log.record({
            type: 'diagnostic',
            at,
            code: 'PLA_GROUP_FALLBACK',
            message: `Layer "${layer.id}" has no variation group "${resolved.fallbackFrom}"; using fallback.`,
          })
        }
        const key = selectionStateKey(eventId, layer.id, resolved.groupKey)
        const state = selection.get(key) ?? initialSelectionState
        const result = selectVariations(
          state,
          {
            items: resolved.items,
            mode: layer.playlist.mode,
            avoidImmediateRepeat: layer.playlist.avoidImmediateRepeat,
            now: at,
          },
          rng,
        )
        selection.set(key, result.state)

        for (const pick of result.picks) {
          log.record({ type: 'variation', at, layerId: layer.id, itemId: pick.id })
          voiceStart(at, eventId, instanceId, layer.id, gainDb, pitchSemitones, pick.id)
        }
      } else if (layer.audio !== undefined) {
        voiceStart(at, eventId, instanceId, layer.id, gainDb, pitchSemitones)
      } else if (layer.scatter !== undefined) {
        scheduleScatter({
          event,
          layer,
          now: at,
          entryPosition: 0,
          passEnd: (layer.startTime ?? 0) + (layer.duration ?? 0),
          pass: actionPass,
          elapsed: 0,
        })
      }
    }

    return true
  }

  const startTimeline = (eventId: string, at: number): string => {
    const event = eventById(eventId)
    if (event === undefined || event.type !== 'timeline') {
      throw new Error(`Unknown timeline event "${eventId}".`)
    }

    timelineCount += 1
    const id = `tl_${timelineCount}`
    const step = createTransport(transportOf(event), at)
    const instance: TimelineInstance = {
      id,
      event,
      transport: step.state,
      startedAt: at,
      pass: 0,
    }
    instances.set(id, instance)

    for (const observation of step.observations) log.record(observation)

    const segment = segmentById(event, step.state.segmentId)
    if (segment !== undefined) scheduleSegmentScatter(instance, segment, at, 0)

    return id
  }

  const goto = (instanceId: string, segmentId: string, at: number): void => {
    const instance = instances.get(instanceId)
    if (instance === undefined) return

    const step = jumpTransport(instance.transport, transportOf(instance.event), segmentId, at)
    instance.transport = step.state
    for (const observation of step.observations) log.record(observation)

    if (step.observations.some((observation) => observation.type === 'jump')) {
      instance.pass += 1
      const segment = segmentById(instance.event, step.state.segmentId)
      if (segment !== undefined) scheduleSegmentScatter(instance, segment, at, instance.pass)
    }
  }

  const advance = (to: number): void => {
    for (const instance of instances.values()) {
      if (instance.transport.finished) continue

      const step = advanceTransport(instance.transport, transportOf(instance.event), to)
      instance.transport = step.state
      for (const observation of step.observations) log.record(observation)

      const entered = step.observations.some(
        (observation) =>
          observation.type === 'segment_enter' || observation.type === 'segment_loop',
      )

      if (entered) {
        const segment = segmentById(instance.event, step.state.segmentId)
        if (segment !== undefined) {
          instance.pass += 1
          scheduleSegmentScatter(instance, segment, step.state.anchorClock, instance.pass)
        }
      }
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
