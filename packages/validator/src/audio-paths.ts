import { isBundleRelativePath, toJsonPointer } from '@sprout/core'
import type { Bank, Diagnostic, Layer } from '@sprout/core'

interface AudioReference {
  readonly path: string
  readonly pointer: string
}

const layerAudioReferences = (
  layer: Layer,
  base: ReadonlyArray<string | number>,
): AudioReference[] => {
  const references: AudioReference[] = []

  if (layer.audio !== undefined) {
    references.push({ path: layer.audio, pointer: toJsonPointer([...base, 'audio']) })
  }

  for (const [index, item] of (layer.playlist?.items ?? []).entries()) {
    references.push({
      path: item.audio,
      pointer: toJsonPointer([...base, 'playlist', 'items', index, 'audio']),
    })
  }

  for (const [index, item] of (layer.scatter?.items ?? []).entries()) {
    references.push({
      path: item.audio,
      pointer: toJsonPointer([...base, 'scatter', 'items', index, 'audio']),
    })
  }

  return references
}

/**
 * Check every audio reference for path safety (spec.md BANK-1, BANK-6). Structural
 * validation has already run, so the document can be treated as a Bank.
 */
export function checkAudioPaths(bank: Bank): Diagnostic[] {
  const diagnostics: Diagnostic[] = []

  for (const [eventIndex, event] of bank.events.entries()) {
    for (const [layerIndex, layer] of event.layers.entries()) {
      const base = ['events', eventIndex, 'layers', layerIndex]

      for (const reference of layerAudioReferences(layer, base)) {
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
    }
  }

  return diagnostics
}

/** Resolve a validated audio reference against a bundle directory. */
export function resolveAudioPath(bundleDirectory: string, reference: string): string {
  if (!isBundleRelativePath(reference)) {
    throw new Error(`Illegal bundle-relative audio path: ${reference}`)
  }

  return `${bundleDirectory.replace(/[\\/]+$/, '')}/${reference}`
}
