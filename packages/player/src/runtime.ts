import type { Bank, Event, Segment } from '@sprout/core'

import { createBufferCache } from './audio/buffers.js'
import type { AudioLoader } from './audio/buffers.js'
import { buildVoice } from './audio/voice.js'
import type { BuiltVoice } from './audio/voice.js'
import { createRng } from './random.js'
import type { Rng } from './random.js'
import type { SelectionState, SelectorArguments } from './select.js'

export interface RuntimeOptions {
  readonly seed?: number
  readonly loader: AudioLoader
}

export interface RuntimeVoiceInfo {
  readonly id: string
  readonly eventId: string
  readonly kind: 'action' | 'timeline'
  readonly startedAt: number
  readonly endsAt: number
}

export interface RuntimeTriggerOptions {
  /** Named selector arguments for playlist variation groups (PLA-8, PLA-9). */
  readonly selectors?: SelectorArguments
}

export interface Runtime {
  /** Fire an action event. Returns false when the voice limit rejects it. */
  trigger(eventId: string, at?: number, options?: RuntimeTriggerOptions): boolean
  /** Start a timeline and return its instance id. */
  startTimeline(eventId: string, at?: number): string
  /** Jump a timeline to another segment, crossfading voices (JMP-2). */
  goto(
    instanceId: string,
    segmentId: string,
    at?: number,
    options?: { readonly crossfadeSec?: number },
  ): void
  stopTimeline(instanceId: string, at?: number): void
  stopVoice(voiceId: string, at?: number): void
  setParameter(name: string, value: number): void
  /** Schedule the next timeline pass, apply envelopes and release voices. */
  update(now?: number): void
  isRunning(id: string): boolean
  readonly voices: ReadonlyMap<string, RuntimeVoiceInfo>
  readonly supportedFxTypes: readonly string[]
  readonly supportedCodecs: readonly string[]
}

const LOOKAHEAD = 0.1

/** Required v1 codecs decoded by the browser path (plan.md D10). */
export const SUPPORTED_CODECS = ['wav', 'ogg'] as const

/** Short click-safe fade at voice starts/stops (EVT-12), capped by the schema. */
const edgeFade = (event: Event): number => Math.min(0.1, Math.max(0, event.edgeFadeSec ?? 0.005))

export const SUPPORTED_FX_TYPES = [
  'gain',
  'lowpass',
  'highpass',
  'bandpass',
  'peaking',
  'lowshelf',
  'highshelf',
  'compressor',
  'delay',
] as const

const audioPaths = (bank: Bank): string[] => {
  const paths = new Set<string>()

  for (const event of bank.events) {
    for (const layer of event.layers) {
      if (layer.audio !== undefined) paths.add(layer.audio)
      for (const item of layer.playlist?.items ?? []) paths.add(item.audio)
      for (const item of layer.scatter?.items ?? []) paths.add(item.audio)
    }
  }

  return [...paths]
}

const layerEnd = (
  layer: Event['layers'][number],
  buffers: ReadonlyMap<string, AudioBuffer>,
): number => {
  const start = layer.startTime ?? 0

  if (layer.duration !== undefined) return start + layer.duration
  if (layer.audio !== undefined) return start + (buffers.get(layer.audio)?.duration ?? 0)

  const items = layer.playlist?.items ?? layer.scatter?.items ?? []
  return start + Math.max(0, ...items.map((item) => buffers.get(item.audio)?.duration ?? 0))
}

const voiceEnd = (event: Event, buffers: ReadonlyMap<string, AudioBuffer>): number =>
  Math.max(0, ...event.layers.map((layer) => layerEnd(layer, buffers)))

const timelineSegments = (event: Event): readonly Segment[] => event.segments ?? []

const segmentOf = (event: Event, segmentId: string | null): Segment | undefined =>
  segmentId === null
    ? undefined
    : timelineSegments(event).find((segment) => segment.id === segmentId)

interface TimelineInstance {
  readonly id: string
  readonly event: Event
  segmentId: string
  pass: number
  readonly startedAt: number
  voiceStart: number
  voice: BuiltVoice
  endsAt: number
  finished: boolean
}

/**
 * Web Audio runtime: action events and timeline passes. Timeline voices are
 * scheduled one segment at a time; `update` schedules the next pass before the
 * current one ends, so loops and linear progression stay gapless (SEG-5, SEG-6).
 */
export async function createRuntime(
  context: AudioContext,
  bank: Bank,
  options: RuntimeOptions,
): Promise<Runtime> {
  const seed = options.seed ?? 0
  const cache = createBufferCache(context, options.loader)
  const buffers = new Map<string, AudioBuffer>()

  await Promise.all(
    audioPaths(bank).map(async (path) => {
      buffers.set(path, await cache.get(path))
    }),
  )

  const values = new Map<string, number>()
  for (const parameter of bank.parameters ?? []) values.set(parameter.name, parameter.defaultValue)
  for (const event of bank.events) {
    for (const parameter of event.parameters ?? []) {
      if (!values.has(parameter.name)) values.set(parameter.name, parameter.defaultValue)
    }
  }

  const selection = new Map<string, SelectionState>()
  const rng: Rng = createRng(seed)
  const actions = new Map<
    string,
    { readonly info: RuntimeVoiceInfo; readonly voice: BuiltVoice; readonly event: Event }
  >()
  const timelines = new Map<string, TimelineInstance>()
  const passes = new Map<string, number>()
  const eventCooldowns = new Map<string, number>()
  let counter = 0

  const nowOf = (at: number | undefined): number => at ?? context.currentTime

  const prune = (now: number): void => {
    for (const [id, entry] of actions) {
      if (entry.voice.endsAt <= now) actions.delete(id)
    }
  }

  const voicesFor = (eventId: string): string[] =>
    [...actions.entries()].filter(([, entry]) => entry.info.eventId === eventId).map(([id]) => id)

  const steal = (event: Event, now: number): boolean => {
    const ids = voicesFor(event.id)
    const limit = event.maxVoices ?? 8
    if (ids.length < limit) return true

    const policy = event.stealPolicy ?? 'oldest'
    if (policy === 'reject') return false

    const entries = ids
      .map((id) => ({ id, ...actions.get(id)! }))
      .sort((left, right) => left.info.startedAt - right.info.startedAt)

    const victim =
      policy === 'newest'
        ? entries[entries.length - 1]
        : policy === 'quietest'
          ? entries.reduce((quietest, current) =>
              current.voice.output.gain.value < quietest.voice.output.gain.value
                ? current
                : quietest,
            )
          : entries[0]

    if (victim === undefined) return true

    victim.voice.stop(now, 0.05)
    actions.delete(victim.id)
    return true
  }

  const trigger = (eventId: string, at?: number, options: RuntimeTriggerOptions = {}): boolean => {
    const event = bank.events.find((candidate) => candidate.id === eventId)
    if (event === undefined || event.type !== 'action') return false

    const now = nowOf(at)
    prune(now)

    const cooldown = event.cooldownSec ?? 0
    const lastStart = eventCooldowns.get(event.id)
    if (cooldown > 0 && lastStart !== undefined && now - lastStart < cooldown) {
      return false
    }
    if (!steal(event, now)) return false
    eventCooldowns.set(event.id, now)

    const pass = passes.get(event.id) ?? 0
    passes.set(event.id, pass + 1)

    const voice = buildVoice({
      context,
      buffers,
      event,
      ...(bank.parameters === undefined ? {} : { bankParameters: bank.parameters }),
      values,
      now,
      entryPosition: 0,
      endPosition: voiceEnd(event, buffers),
      elapsed: 0,
      seed,
      pass,
      rng,
      selection,
      ...(options.selectors === undefined ? {} : { selectors: options.selectors }),
    })
    voice.fadeIn(now, edgeFade(event))

    counter += 1
    const id = `voice_${counter}`
    actions.set(id, {
      info: { id, eventId: event.id, kind: 'action', startedAt: now, endsAt: voice.endsAt },
      voice,
      event,
    })

    return true
  }

  const buildPass = (
    instance: Pick<TimelineInstance, 'event' | 'startedAt'>,
    segment: Segment,
    now: number,
    pass: number,
  ): BuiltVoice =>
    buildVoice({
      context,
      buffers,
      event: instance.event,
      ...(bank.parameters === undefined ? {} : { bankParameters: bank.parameters }),
      values,
      now,
      entryPosition: segment.start,
      endPosition: segment.end,
      elapsed: now - instance.startedAt,
      seed,
      pass,
      rng,
      selection,
    })

  const startTimeline = (eventId: string, at?: number): string => {
    const event = bank.events.find((candidate) => candidate.id === eventId)
    if (event === undefined || event.type !== 'timeline') {
      throw new Error(`Unknown timeline event "${eventId}".`)
    }
    if (event.startSegmentId === undefined) {
      throw new Error(`Timeline event "${eventId}" has no start segment.`)
    }

    const segment = segmentOf(event, event.startSegmentId)
    if (segment === undefined) throw new Error(`Unknown start segment "${event.startSegmentId}".`)

    const now = nowOf(at)
    const voice = buildPass({ event, startedAt: now }, segment, now, 0)
    voice.fadeIn(now, edgeFade(event))

    counter += 1
    const id = `timeline_${counter}`
    timelines.set(id, {
      id,
      event,
      segmentId: segment.id,
      pass: 0,
      startedAt: now,
      voiceStart: now,
      voice,
      endsAt: now + (segment.end - segment.start),
      finished: false,
    })

    return id
  }

  const scheduleNext = (instance: TimelineInstance): void => {
    const segment = segmentOf(instance.event, instance.segmentId)
    if (segment === undefined) {
      instance.finished = true
      return
    }

    let next: Segment
    let entry: number
    let start: number

    if (segment.loop === true) {
      next = segment
      entry = segment.start
      start = instance.endsAt
    } else {
      const candidate = timelineSegments(instance.event).find((later) => later.start >= segment.end)

      if (candidate === undefined) {
        instance.finished = true
        return
      }

      next = candidate
      entry = candidate.start
      start = instance.endsAt + Math.max(0, candidate.start - segment.end)
    }

    const voice = buildPass(instance, next, start, instance.pass + 1)
    instance.segmentId = next.id
    instance.pass += 1
    instance.voice = voice
    instance.voiceStart = start
    instance.endsAt = start + (next.end - entry)
    instance.finished = false
  }

  const advance = (instance: TimelineInstance, now: number): void => {
    if (instance.finished || now < instance.voiceStart) return

    for (const binding of instance.voice.timeline) {
      binding.apply(now - instance.startedAt, now)
    }

    if (instance.endsAt - now > LOOKAHEAD) return
    scheduleNext(instance)
  }

  const goto = (
    instanceId: string,
    segmentId: string,
    at?: number,
    options?: { readonly crossfadeSec?: number },
  ): void => {
    const instance = timelines.get(instanceId)
    if (instance === undefined) return

    const segment = segmentOf(instance.event, segmentId)
    if (segment === undefined) return

    const now = nowOf(at)
    const requested = options?.crossfadeSec ?? instance.event.defaultCrossfadeSec ?? 0.05
    // crossfadeSec = 0 is a hard switch, still bounded by the edge fade (JMP-2, EVT-12).
    const fade = requested > 0 ? requested : edgeFade(instance.event)

    instance.voice.stop(now, fade)
    const voice = buildPass(instance, segment, now, instance.pass + 1)
    voice.fadeIn(now, fade)

    instance.segmentId = segment.id
    instance.pass += 1
    instance.voice = voice
    instance.voiceStart = now
    instance.endsAt = now + (segment.end - segment.start)
    instance.finished = false
  }

  const stopTimeline = (instanceId: string, at?: number): void => {
    const instance = timelines.get(instanceId)
    if (instance === undefined) return
    instance.voice.stop(nowOf(at), 0.05)
    instance.finished = true
    timelines.delete(instanceId)
  }

  const stopVoice = (voiceId: string, at?: number): void => {
    const entry = actions.get(voiceId)
    if (entry === undefined) return
    entry.voice.stop(nowOf(at), 0.05)
    actions.delete(voiceId)
  }

  const setParameter = (name: string, value: number): void => {
    if (!values.has(name) || !Number.isFinite(value)) return
    values.set(name, value)
    const now = context.currentTime

    for (const entry of actions.values()) entry.voice.setters.get(name)?.(value, now)
    for (const instance of timelines.values()) {
      instance.voice.setters.get(name)?.(value, now)
    }
  }

  const update = (now = context.currentTime): void => {
    prune(now)
    for (const instance of timelines.values()) advance(instance, now)
  }

  const isRunning = (id: string): boolean => {
    if (actions.has(id)) return true
    const instance = timelines.get(id)
    return instance !== undefined && !instance.finished
  }

  return {
    trigger,
    startTimeline,
    goto,
    stopTimeline,
    stopVoice,
    setParameter,
    update,
    isRunning,
    get voices(): ReadonlyMap<string, RuntimeVoiceInfo> {
      const combined = new Map<string, RuntimeVoiceInfo>()

      for (const [id, entry] of actions) combined.set(id, entry.info)
      for (const [id, instance] of timelines) {
        combined.set(id, {
          id,
          eventId: instance.event.id,
          kind: 'timeline',
          startedAt: instance.startedAt,
          endsAt: instance.endsAt,
        })
      }

      return combined
    },
    supportedFxTypes: SUPPORTED_FX_TYPES,
    supportedCodecs: SUPPORTED_CODECS,
  }
}
