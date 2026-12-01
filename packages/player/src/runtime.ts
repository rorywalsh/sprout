import type { Bank, Event } from '@sprout/core'

import { createBufferCache } from './audio/buffers.js'
import type { AudioLoader } from './audio/buffers.js'
import { buildVoice } from './audio/voice.js'
import type { BuiltVoice } from './audio/voice.js'
import { createRng } from './random.js'
import type { Rng } from './random.js'
import type { SelectionState } from './select.js'

export interface RuntimeOptions {
  readonly seed?: number
  readonly loader: AudioLoader
}

export interface RuntimeVoiceInfo {
  readonly id: string
  readonly eventId: string
  readonly startedAt: number
  readonly endsAt: number
}

export interface Runtime {
  /** Fire an action event. Returns false when the voice limit rejects it. */
  trigger(eventId: string, at?: number): boolean
  stopVoice(voiceId: string, at?: number): void
  setParameter(name: string, value: number): void
  /** Apply timeline envelopes and release finished voices. Call from a scheduler. */
  update(now?: number): void
  readonly voices: ReadonlyMap<string, RuntimeVoiceInfo>
  readonly supportedFxTypes: readonly string[]
}

const SUPPORTED_FX_TYPES = [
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

/**
 * Web Audio runtime for action events (timeline voices land next). It preloads and
 * decodes every referenced file, then builds a graph per trigger with selection,
 * scatter, groups, FX, parameters and voice stealing.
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
  const active = new Map<
    string,
    { readonly info: RuntimeVoiceInfo; readonly voice: BuiltVoice; readonly event: Event }
  >()
  const passes = new Map<string, number>()
  let counter = 0

  const nowOf = (at: number | undefined): number => at ?? context.currentTime

  const prune = (now: number): void => {
    for (const [id, entry] of active) {
      if (entry.voice.endsAt <= now) active.delete(id)
    }
  }

  const voicesFor = (eventId: string): string[] =>
    [...active.entries()].filter(([, entry]) => entry.info.eventId === eventId).map(([id]) => id)

  const steal = (event: Event, now: number): boolean => {
    const ids = voicesFor(event.id)
    const limit = event.maxVoices ?? 8
    if (ids.length < limit) return true

    const policy = event.stealPolicy ?? 'oldest'
    if (policy === 'reject') return false

    const entries = ids
      .map((id) => ({ id, ...active.get(id)! }))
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
    active.delete(victim.id)
    return true
  }

  const trigger = (eventId: string, at?: number): boolean => {
    const event = bank.events.find((candidate) => candidate.id === eventId)
    if (event === undefined || event.type !== 'action') return false

    const now = nowOf(at)
    prune(now)
    if (!steal(event, now)) return false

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
    })

    counter += 1
    const id = `voice_${counter}`
    active.set(id, {
      info: { id, eventId: event.id, startedAt: now, endsAt: voice.endsAt },
      voice,
      event,
    })

    return true
  }

  const stopVoice = (voiceId: string, at?: number): void => {
    const entry = active.get(voiceId)
    if (entry === undefined) return
    entry.voice.stop(nowOf(at), 0.05)
    active.delete(voiceId)
  }

  const setParameter = (name: string, value: number): void => {
    if (!values.has(name) || !Number.isFinite(value)) return
    values.set(name, value)
    const now = context.currentTime

    for (const entry of active.values()) {
      entry.voice.setters.get(name)?.(value, now)
    }
  }

  const update = (now = context.currentTime): void => {
    prune(now)

    for (const entry of active.values()) {
      const elapsed = now - entry.info.startedAt
      for (const binding of entry.voice.timeline) binding.apply(elapsed, now)
    }
  }

  return {
    trigger,
    stopVoice,
    setParameter,
    update,
    get voices(): ReadonlyMap<string, RuntimeVoiceInfo> {
      return new Map([...active].map(([id, entry]) => [id, entry.info]))
    },
    supportedFxTypes: SUPPORTED_FX_TYPES,
  }
}
