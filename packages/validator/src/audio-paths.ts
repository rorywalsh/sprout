import { join } from 'node:path'

import { isBundleRelativePath, toJsonPointer } from '@sprout/core'
import type { Bank, Diagnostic, Event, Layer } from '@sprout/core'

export interface AudioReference {
  readonly path: string
  /** JSON pointer to the string that holds the path. */
  readonly pointer: string
  /** True when the layer overlaps a looping segment, so gapless matters (BANK-11). */
  readonly looped: boolean
}

/** Does this layer's span intersect a looping segment of its event? */
function layerIsLooped(event: Event, layer: Layer): boolean {
  if (event.type !== 'timeline' || event.segments === undefined) return false

  const start = layer.startTime ?? 0
  const eventDuration = event.duration ?? 0
  const end = start + (layer.duration ?? Math.max(0, eventDuration - start))

  return event.segments.some(
    (segment) => segment.loop === true && segment.start < end && segment.end > start,
  )
}

const layerReferences = (
  event: Event,
  layer: Layer,
  base: ReadonlyArray<string | number>,
): AudioReference[] => {
  const looped = layerIsLooped(event, layer)
  const references: AudioReference[] = []

  if (layer.audio !== undefined) {
    references.push({
      path: layer.audio,
      pointer: toJsonPointer([...base, 'audio']),
      looped,
    })
  }

  for (const [index, item] of (layer.playlist?.items ?? []).entries()) {
    references.push({
      path: item.audio,
      pointer: toJsonPointer([...base, 'playlist', 'items', index, 'audio']),
      looped,
    })
  }

  for (const [index, item] of (layer.scatter?.items ?? []).entries()) {
    references.push({
      path: item.audio,
      pointer: toJsonPointer([...base, 'scatter', 'items', index, 'audio']),
      looped,
    })
  }

  return references
}

/** Every audio reference in the bank, in document order. */
export function collectAudioReferences(bank: Bank): AudioReference[] {
  const references: AudioReference[] = []

  for (const [eventIndex, event] of bank.events.entries()) {
    for (const [layerIndex, layer] of event.layers.entries()) {
      references.push(
        ...layerReferences(event, layer, ['events', eventIndex, 'layers', layerIndex]),
      )
    }
  }

  return references
}

/**
 * Check every audio reference for path safety (spec.md BANK-1, BANK-6). Structural
 * validation has already run, so the document can be treated as a Bank.
 */
export function checkAudioPaths(references: readonly AudioReference[]): Diagnostic[] {
  const diagnostics: Diagnostic[] = []

  for (const reference of references) {
    if (isBundleRelativePath(reference.path)) continue

    const escape = reference.path.split('/').includes('..')

    diagnostics.push({
      code: escape ? 'BANK_PATH_ESCAPE' : 'BANK_PATH_INVALID',
      severity: 'error',
      pointer: reference.pointer,
      message: escape
        ? `Audio path escapes the bundle: "${reference.path}".`
        : `Illegal bundle-relative audio path: "${reference.path}".`,
      hint: escape
        ? 'Audio references must stay inside the bundle; remove any ".." segments (spec.md BANK-1).'
        : 'Use lowercase letters, digits, dot, dash, underscore and forward slashes only.',
    })
  }

  return diagnostics
}

/** Resolve a validated audio reference against a bundle directory. */
export function resolveAudioPath(bundleDirectory: string, reference: string): string {
  if (!isBundleRelativePath(reference)) {
    throw new Error(`Illegal bundle-relative audio path: ${reference}`)
  }

  return join(bundleDirectory, ...reference.split('/'))
}
