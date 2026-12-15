import type { Bank } from '@sprout/core'
import type { Observation } from '@sprout/player'

import type { AdapterCapabilities, CapabilityProfile } from './adapter.js'

export const PROTOCOL_VERSION = 1

/**
 * Commands are one JSON object per line on the adapter's stdin. Every command carries an
 * `id`; the adapter answers with `ack` (or `capabilities`/`done`) after it has emitted any
 * observations the command produced.
 */
export type AdapterCommand =
  | {
      readonly type: 'load'
      readonly id: number
      readonly bundle: string
      readonly bank: Bank
      readonly seed: number
      readonly profile?: CapabilityProfile
    }
  | {
      readonly type: 'trigger'
      readonly id: number
      readonly event: string
      readonly at: number
      readonly selectors?: Readonly<Record<string, string>>
    }
  | {
      readonly type: 'start'
      readonly id: number
      readonly event: string
      readonly instance: string
      readonly at: number
    }
  | {
      readonly type: 'jump'
      readonly id: number
      readonly instance: string
      readonly segment: string
      readonly at: number
      readonly crossfadeSec?: number
    }
  | { readonly type: 'stop'; readonly id: number; readonly instance: string; readonly at: number }
  | {
      readonly type: 'parameter'
      readonly id: number
      readonly name: string
      readonly value: number
      readonly at: number
    }
  | { readonly type: 'advance'; readonly id: number; readonly at: number }
  | { readonly type: 'capabilities'; readonly id: number }
  | { readonly type: 'finish'; readonly id: number }

/** The first line an adapter writes, so the runner can fail fast on a version mismatch. */
export interface AdapterReady {
  readonly type: 'ready'
  readonly protocol: number
}

/** Observations may be written at any point before the ack of the command that caused them. */
export interface AdapterObservation {
  readonly type: 'observation'
  readonly observation: Observation
}

export interface AdapterAck {
  readonly type: 'ack'
  readonly id: number
}

export interface AdapterCapabilitiesMessage extends AdapterCapabilities {
  readonly type: 'capabilities'
  readonly id: number
}

export interface AdapterDone {
  readonly type: 'done'
  readonly id: number
}

export interface AdapterError {
  readonly type: 'error'
  readonly id?: number
  readonly message: string
}

export type AdapterMessage =
  | AdapterReady
  | AdapterObservation
  | AdapterAck
  | AdapterCapabilitiesMessage
  | AdapterDone
  | AdapterError

/** Parse one line from an adapter; returns `undefined` for blank lines. */
export function parseAdapterMessage(line: string): AdapterMessage {
  const trimmed = line.trim()
  if (trimmed === '') throw new Error('Empty protocol line.')

  const value: unknown = JSON.parse(trimmed)
  if (typeof value !== 'object' || value === null || !('type' in value)) {
    throw new Error(`Protocol line is not an object: ${trimmed}`)
  }

  return value as AdapterMessage
}
