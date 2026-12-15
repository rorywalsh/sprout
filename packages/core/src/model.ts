/**
 * TypeScript view of the v2.1.0 bank document (spec.md §6). It mirrors the JSON
 * Schema; the schema remains normative and `packages/validator/src/schema.test.ts`
 * guards the property vocabulary. Optional fields are absent-or-defaulted per spec.
 */
export type EventType = 'action' | 'timeline'
export type StealPolicy = 'oldest' | 'newest' | 'quietest' | 'reject'
export type PlaylistMode = 'random' | 'shuffle' | 'round_robin' | 'concurrent'
export type EnvelopeDomain = 'timeline_seconds' | 'timeline_normalized'
export type EnvelopeCurve = 'linear' | 'step' | 'smooth' | 'exp'
export type TargetScope = 'bank' | 'event' | 'layer' | 'group' | 'fx'
export type FxType =
  | 'gain'
  | 'lowpass'
  | 'highpass'
  | 'bandpass'
  | 'peaking'
  | 'lowshelf'
  | 'highshelf'
  | 'compressor'
  | 'delay'

/** Property names from `schema/properties.json` (spec.md §6.7). */
export type PropertyName =
  | 'gainDb'
  | 'pan'
  | 'pitchSemitones'
  | 'reverbSend'
  | 'spawnRate'
  | 'cutoffHz'
  | 'q'
  | 'thresholdDb'
  | 'ratio'
  | 'attackMs'
  | 'releaseMs'
  | 'kneeDb'
  | 'timeMs'
  | 'feedback'
  | 'mix'

export type Extensions = Record<string, unknown>

export interface EnvelopePoint {
  x: number
  value: number
  curve?: EnvelopeCurve
}

export interface Envelope {
  enabled: boolean
  domain?: EnvelopeDomain
  points: EnvelopePoint[]
}

export interface ParameterTarget {
  scope: TargetScope
  /** Core property from `schema/properties.json`; mutually exclusive with providerParam. */
  property?: PropertyName
  /** Provider-owned parameter id, normalized 0..1; mutually exclusive with property. */
  providerParam?: string
  layerId?: string
  groupId?: string
  fxId?: string
}

export interface Parameter {
  id: string
  name: string
  label?: string
  defaultValue: number
  min: number
  max: number
  target?: ParameterTarget
  envelope?: Envelope
  extensions?: Extensions
}

/** Timeline span. `loop` repeats the span instead of advancing (SEG-5). */
export interface Segment {
  id: string
  name: string
  start: number
  end: number
  loop?: boolean
}

export interface PlaylistItem {
  id: string
  audio: string
  group?: string
  weight?: number
  gainDb?: number
  pitchSemitones?: number
}

export interface Playlist {
  mode: PlaylistMode
  avoidImmediateRepeat?: boolean
  selector?: string
  defaultGroup?: string
  items: PlaylistItem[]
}

export interface Scatter {
  items: PlaylistItem[]
  spawnRate?: number
  spawnRateRandom?: number
  maxSpawnCount?: number
  maxConcurrent?: number
  avoidImmediateRepeat?: boolean
  cooldownSec?: number
  panSpread?: number
  gainRandomDb?: number
  pitchRandomSemitones?: number
}

/** Provider-backed procedural source (SRC-1…SRC-6). */
export interface Generator {
  provider: string
  /** Declared public provider parameters, normalized 0..1. */
  params?: Record<string, number>
}

export interface FxProcessor {
  id: string
  type: FxType
  bypass?: boolean
  params: Record<string, number>
  extensions?: Extensions
}

export interface Group {
  id: string
  name: string
  gainDb?: number
  pan?: number
  fx?: FxProcessor[]
  extensions?: Extensions
}

/** Exactly one of `audio`, `playlist`, `scatter` or `generator` is present (LAY-2). */
export interface Layer {
  id: string
  name?: string
  startTime?: number
  duration?: number
  gainDb?: number
  pan?: number
  pitchSemitones?: number
  pitchRandomSemitones?: number
  gainRandomDb?: number
  groupId?: string
  audio?: string
  playlist?: Playlist
  scatter?: Scatter
  generator?: Generator
  extensions?: Extensions
}

export interface Event {
  id: string
  name: string
  type: EventType
  gainDb?: number
  pan?: number
  pitchSemitones?: number
  duration?: number
  maxVoices?: number
  stealPolicy?: StealPolicy
  cooldownSec?: number
  defaultCrossfadeSec?: number
  edgeFadeSec?: number
  startSegmentId?: string
  segments?: Segment[]
  layers: Layer[]
  groups?: Group[]
  fx?: FxProcessor[]
  parameters?: Parameter[]
  extensions?: Extensions
}

export interface Bank {
  $schema?: string
  schemaVersion: string
  bankId: string
  name: string
  parameters?: Parameter[]
  events: Event[]
  extensions?: Extensions
}
