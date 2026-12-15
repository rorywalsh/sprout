import type { Event, Layer, Parameter } from '@sprout/core'

import { evaluateEnvelope } from '../envelope.js'
import { createRng, hashSeed } from '../random.js'
import type { Rng } from '../random.js'
import { planScatter } from '../scatter.js'
import {
  initialSelectionState,
  resolvePlaylistItems,
  selectionStateKey,
  selectVariations,
} from '../select.js'
import type { SelectionState, SelectorArguments } from '../select.js'
import { createFxChain, dbToGain } from './fx.js'
import type { FxChain } from './fx.js'

export interface VoiceBuildOptions {
  readonly context: BaseAudioContext
  readonly buffers: ReadonlyMap<string, AudioBuffer>
  readonly event: Event
  readonly bankParameters?: readonly Parameter[]
  readonly values: ReadonlyMap<string, number>
  /** Audio-context time corresponding to `entryPosition`. */
  readonly now: number
  /** Event-timeline position where this voice enters. */
  readonly entryPosition: number
  /** Event-timeline position where it stops scheduling. */
  readonly endPosition: number
  /** Monotonic voice time, for timeline-domain envelopes (Q4). */
  readonly elapsed: number
  readonly seed: number
  readonly pass: number
  readonly rng: Rng
  /** Shared per-(event, layer, group) selection state. */
  readonly selection: Map<string, SelectionState>
  /** Trigger selector arguments for playlist variation groups (PLA-8, PLA-9). */
  readonly selectors?: SelectorArguments
}

export interface TimelineBinding {
  readonly parameter: Parameter
  apply(elapsed: number, at: number): void
}

export interface BuiltVoice {
  readonly output: GainNode
  readonly endsAt: number
  readonly setters: ReadonlyMap<string, (value: number, at: number) => void>
  readonly timeline: readonly TimelineBinding[]
  /** Fade out over `fadeSec`, then stop the sources (used by steal and jumps). */
  stop(at: number, fadeSec: number): void
  /** Equal-power fade-in after a crossfade. */
  fadeIn(at: number, fadeSec: number): void
}

const clampPan = (value: number): number => Math.min(1, Math.max(-1, value))

const pitchRate = (semitones: number): number => Math.max(0.01, Math.pow(2, semitones / 12))

const curve = (steps: number, fn: (t: number) => number): Float32Array =>
  Float32Array.from({ length: steps }, (_, index) => fn(index / (steps - 1)))

const FADE_IN = curve(32, (t) => Math.sin((t * Math.PI) / 2))
const FADE_OUT = curve(32, (t) => Math.cos((t * Math.PI) / 2))

/**
 * Build one voice: sources → layer gain/pan → group bus → FX → event gain/pan →
 * output (spec.md GRP-3). The same builder serves action events and timeline passes;
 * only `entryPosition`/`endPosition` change.
 */
export function buildVoice(options: VoiceBuildOptions): BuiltVoice {
  const { context, event, buffers } = options

  const output = context.createGain()
  output.connect(context.destination)

  const eventGain = context.createGain()
  const eventPan = context.createStereoPanner()
  const master = createFxChain(context, event.fx)

  master.output.connect(eventGain)
  eventGain.connect(eventPan)
  eventPan.connect(output)

  eventGain.gain.value = dbToGain(event.gainDb ?? 0)
  eventPan.pan.value = clampPan(event.pan ?? 0)

  interface GroupBus {
    readonly input: AudioNode
    readonly gain: GainNode
    readonly pan: StereoPannerNode
    readonly chain: FxChain
  }

  const groups = new Map<string, GroupBus>()

  for (const group of event.groups ?? []) {
    const chain = createFxChain(context, group.fx)
    const gain = context.createGain()
    const pan = context.createStereoPanner()

    gain.gain.value = dbToGain(group.gainDb ?? 0)
    pan.pan.value = clampPan(group.pan ?? 0)

    chain.output.connect(gain)
    gain.connect(pan)
    pan.connect(master.input)

    groups.set(group.id, { input: chain.input, gain, pan, chain })
  }

  interface LayerBus {
    readonly input: GainNode
    readonly gain: GainNode
    readonly pan: StereoPannerNode
  }

  const layers = new Map<string, LayerBus>()
  const sources: AudioBufferSourceNode[] = []
  let endsAt = options.now + Math.max(0, options.endPosition - options.entryPosition)

  const connectSources = (layer: Layer, bus: LayerBus, layerRandomPitch: number): void => {
    const layerStart = layer.startTime ?? 0
    const layerEnd = Math.min(
      layer.duration === undefined ? options.endPosition : layerStart + layer.duration,
      options.endPosition,
    )
    const windowStart = Math.max(layerStart, options.entryPosition)
    const windowEnd = Math.min(layerEnd, options.endPosition)

    if (windowStart >= windowEnd) return

    const when = options.now + (windowStart - options.entryPosition)
    const offset = windowStart - layerStart
    const duration = windowEnd - windowStart

    const schedule = (
      audio: string,
      gainDb: number,
      semitones: number,
      pan: number | undefined,
    ): void => {
      const buffer = buffers.get(audio)
      if (buffer === undefined) return

      const source = context.createBufferSource()
      source.buffer = buffer
      source.playbackRate.value = pitchRate(
        (layer.pitchSemitones ?? 0) + semitones + layerRandomPitch,
      )

      const sourceGain = context.createGain()
      sourceGain.gain.value = dbToGain(gainDb)

      let tail: AudioNode = sourceGain
      if (pan !== undefined) {
        const panner = context.createStereoPanner()
        panner.pan.value = clampPan((layer.pan ?? 0) + pan)
        sourceGain.connect(panner)
        tail = panner
      }

      source.connect(sourceGain)
      tail.connect(bus.input)

      const available = Math.min(duration, Math.max(0, buffer.duration - offset))
      source.start(when, offset, available)
      sources.push(source)
      endsAt = Math.max(endsAt, when + available)
    }

    if (layer.audio !== undefined) {
      schedule(layer.audio, 0, 0, undefined)
      return
    }

    if (layer.playlist !== undefined) {
      const resolved = resolvePlaylistItems(layer.playlist, options.selectors)
      const key = selectionStateKey(event.id, layer.id, resolved.groupKey)
      const state = options.selection.get(key) ?? initialSelectionState
      const result = selectVariations(
        state,
        {
          items: resolved.items,
          mode: layer.playlist.mode,
          avoidImmediateRepeat: layer.playlist.avoidImmediateRepeat,
          now: options.now,
        },
        options.rng,
      )
      options.selection.set(key, result.state)

      for (const pick of result.picks) {
        schedule(pick.audio, pick.gainDb ?? 0, pick.pitchSemitones ?? 0, undefined)
      }
      return
    }

    if (layer.scatter !== undefined) {
      const key = `${event.id}/${layer.id}`
      const plan = planScatter(
        {
          scatter: layer.scatter,
          eventId: event.id,
          layerId: layer.id,
          pass: options.pass,
          baseSeed: options.seed,
          layerStart,
          layerEnd,
          entryTime: windowStart,
          spawnRate: spawnRateFor(layer, options.elapsed),
        },
        options.selection.get(key) ?? initialSelectionState,
      )
      options.selection.set(key, plan.state)

      const maxConcurrent = layer.scatter.maxConcurrent ?? 8
      const activeSpawns: number[] = []

      for (const spawn of plan.spawns) {
        while (activeSpawns.length > 0 && activeSpawns[0]! <= spawn.at) activeSpawns.shift()
        if (activeSpawns.length >= maxConcurrent) continue

        const spawnWhen = options.now + (spawn.at - options.entryPosition)

        const buffer = buffers.get(spawn.audio)
        if (buffer === undefined) continue

        // Tails may ring past the layer span, but never past the pass/event end (SCT-3).
        const spawnDuration = Math.min(buffer.duration, options.endPosition - spawn.at)
        if (spawnDuration <= 0) continue

        const source = context.createBufferSource()
        source.buffer = buffer
        source.playbackRate.value = pitchRate(
          (layer.pitchSemitones ?? 0) + spawn.pitchSemitones + layerRandomPitch,
        )

        const sourceGain = context.createGain()
        sourceGain.gain.value = dbToGain(spawn.gainDb)

        const panner = context.createStereoPanner()
        panner.pan.value = clampPan((layer.pan ?? 0) + spawn.pan)

        source.connect(sourceGain)
        sourceGain.connect(panner)
        panner.connect(bus.input)

        source.start(spawnWhen, 0, spawnDuration)
        sources.push(source)
        activeSpawns.push(spawn.at + spawnDuration)
        endsAt = Math.max(endsAt, spawnWhen + spawnDuration)
      }
    }
  }

  const effective = new Map<string, Parameter>()
  for (const parameter of options.bankParameters ?? []) effective.set(parameter.name, parameter)
  for (const parameter of event.parameters ?? []) effective.set(parameter.name, parameter)

  const spawnRateFor = (layer: Layer, elapsed: number): number => {
    for (const parameter of effective.values()) {
      const target = parameter.target
      if (
        target?.scope !== 'layer' ||
        target.layerId !== layer.id ||
        target.property !== 'spawnRate'
      ) {
        continue
      }

      const raw = options.values.get(parameter.name) ?? parameter.defaultValue
      const envelope = parameter.envelope
      const value = envelope?.enabled === true ? evaluateEnvelope(envelope, elapsed) : raw

      return Math.max(0, value)
    }

    return layer.scatter?.spawnRate ?? 4
  }

  for (const layer of event.layers) {
    const random = createRng(hashSeed(options.seed, event.id, layer.id, options.pass))
    const randomGainDb = -random.next() * (layer.gainRandomDb ?? 0)
    const randomPitch = (random.next() * 2 - 1) * (layer.pitchRandomSemitones ?? 0)

    const input = context.createGain()
    const gain = context.createGain()
    const pan = context.createStereoPanner()

    gain.gain.value = dbToGain((layer.gainDb ?? 0) + randomGainDb)
    pan.pan.value = clampPan(layer.pan ?? 0)

    input.connect(gain)
    gain.connect(pan)

    const target = layer.groupId !== undefined ? groups.get(layer.groupId) : undefined
    pan.connect(target?.input ?? master.input)

    const bus: LayerBus = { input, gain, pan }
    layers.set(layer.id, bus)
    connectSources(layer, bus, randomPitch)
  }

  const setters = new Map<string, (value: number, at: number) => void>()
  const timeline: TimelineBinding[] = []

  const setterFor = (parameter: Parameter): ((value: number, at: number) => void) | undefined => {
    const target = parameter.target
    if (target === undefined) return undefined

    switch (target.scope) {
      case 'event':
        if (target.property === 'gainDb') {
          return (value, at) => eventGain.gain.setTargetAtTime(dbToGain(value), at, 0.01)
        }
        if (target.property === 'pan') {
          return (value, at) => eventPan.pan.setTargetAtTime(clampPan(value), at, 0.01)
        }
        return undefined
      case 'layer': {
        const bus = target.layerId === undefined ? undefined : layers.get(target.layerId)
        if (bus === undefined) return undefined
        if (target.property === 'gainDb') {
          return (value, at) => bus.gain.gain.setTargetAtTime(dbToGain(value), at, 0.01)
        }
        if (target.property === 'pan') {
          return (value, at) => bus.pan.pan.setTargetAtTime(clampPan(value), at, 0.01)
        }
        return undefined
      }
      case 'group': {
        const bus = target.groupId === undefined ? undefined : groups.get(target.groupId)
        if (bus === undefined) return undefined
        if (target.property === 'gainDb') {
          return (value, at) => bus.gain.gain.setTargetAtTime(dbToGain(value), at, 0.01)
        }
        if (target.property === 'pan') {
          return (value, at) => bus.pan.pan.setTargetAtTime(clampPan(value), at, 0.01)
        }
        return undefined
      }
      case 'fx': {
        const chain =
          target.groupId === 'master'
            ? master
            : target.groupId === undefined
              ? undefined
              : groups.get(target.groupId)?.chain
        const fxId = target.fxId
        if (chain === undefined || fxId === undefined) return undefined
        const property = target.property
        if (property === undefined) return undefined
        return (value, at) => {
          chain.set(fxId, property, value, at)
        }
      }
      default:
        return undefined
    }
  }

  for (const parameter of effective.values()) {
    const setter = setterFor(parameter)
    if (setter === undefined) continue

    const current = options.values.get(parameter.name) ?? parameter.defaultValue
    const envelope = parameter.envelope

    if (envelope?.enabled === true) {
      timeline.push({
        parameter,
        apply: (elapsed, at) => setter(evaluateEnvelope(envelope, elapsed), at),
      })
      setter(evaluateEnvelope(envelope, options.elapsed), options.now)
    } else {
      setters.set(parameter.name, setter)
      setter(current, options.now)
    }
  }

  const stop = (at: number, fadeSec: number): void => {
    if (fadeSec <= 0) {
      output.gain.setValueAtTime(0, at)
    } else {
      output.gain.setValueCurveAtTime(FADE_OUT, at, fadeSec)
    }

    for (const source of sources) {
      try {
        source.stop(at + Math.max(0, fadeSec))
      } catch {
        // Already stopped; nothing to do.
      }
    }
  }

  const fadeIn = (at: number, fadeSec: number): void => {
    if (fadeSec <= 0) return
    output.gain.setValueAtTime(0, at)
    output.gain.setValueCurveAtTime(FADE_IN, at, fadeSec)
  }

  return { output, endsAt, setters, timeline, stop, fadeIn }
}
