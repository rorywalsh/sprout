import type { Bank, Diagnostic } from '@sprout/core'

import { checkAudioPaths, collectAudioReferences } from './audio-paths.js'
import { validateAudio } from './audio.js'
import { loadBundle } from './bundle.js'
import { validateStructure } from './structural.js'

export interface ValidationOptions {
  /** Ignore unknown-property failures; see `StructuralOptions.lenient`. */
  readonly lenient?: boolean
}

export interface ValidationResult {
  readonly ok: boolean
  readonly diagnostics: readonly Diagnostic[]
}

/**
 * Validate a bundle directory or a bank.json path.
 *
 * Today this runs the structural stage only; semantic rules (referential integrity,
 * segment geometry, envelopes, audio) land in T026…T031.
 */
export function validate(target: string, options: ValidationOptions = {}): ValidationResult {
  const loaded = loadBundle(target)

  if (!loaded.ok) {
    return { ok: false, diagnostics: loaded.diagnostics }
  }

  const diagnostics = validateStructure(loaded.bundle.document, options)

  // Semantic rules assume a well-shaped document; report structure first.
  if (diagnostics.some((diagnostic) => diagnostic.severity === 'error')) {
    return { ok: false, diagnostics }
  }

  const bank = loaded.bundle.document as Bank
  const references = collectAudioReferences(bank)
  const paths = checkAudioPaths(references)
  const audio = validateAudio(loaded.bundle.directory, references)

  return {
    ok: [...paths, ...audio].every((diagnostic) => diagnostic.severity !== 'error'),
    diagnostics: [...paths, ...audio],
  }
}

export { checkAudioPaths, collectAudioReferences, resolveAudioPath } from './audio-paths.js'
export type { AudioReference } from './audio-paths.js'
export { probeAudio, validateAudio } from './audio.js'
export type { AudioCodec, AudioContainer, AudioProbe } from './audio.js'
export { loadBundle } from './bundle.js'
export type { BundleLoadResult, LoadedBundle } from './bundle.js'
export { createBankValidator, loadBankSchema } from './schema.js'
export { validateStructure } from './structural.js'
export type { StructuralOptions } from './structural.js'
