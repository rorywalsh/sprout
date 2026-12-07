import type { Bank, Diagnostic } from '@sprout/core'

import { checkAudioPaths, collectAudioReferences } from './audio-paths.js'
import { collectAudioDurations, validateAudio } from './audio.js'
import { loadBundle } from './bundle.js'
import { validateSemantics } from './semantic.js'
import { validateStructure } from './structural.js'
import { validateDurationWarnings, validateWarnings } from './warnings.js'

export interface ValidationOptions {
  /** Ignore unknown-property failures; see `StructuralOptions.lenient`. */
  readonly lenient?: boolean
}

export interface ValidationResult {
  readonly ok: boolean
  readonly diagnostics: readonly Diagnostic[]
}

/**
 * Validate a bundle directory or a bank.json path: structure, semantics, paths and audio.
 */
export function validate(target: string, options: ValidationOptions = {}): ValidationResult {
  const loaded = loadBundle(target)

  if (!loaded.ok) {
    return { ok: false, diagnostics: loaded.diagnostics }
  }

  const structural = validateStructure(loaded.bundle.document, options)

  // Semantic rules assume a well-shaped document; report structure first.
  if (structural.some((diagnostic) => diagnostic.severity === 'error')) {
    return { ok: false, diagnostics: structural }
  }

  const bank = loaded.bundle.document as Bank
  const references = collectAudioReferences(bank)
  const durations = collectAudioDurations(loaded.bundle.directory, references)
  const semantics = validateSemantics(bank)
  const warnings = [...validateWarnings(bank), ...validateDurationWarnings(bank, durations)]
  const paths = checkAudioPaths(references)
  const audio = validateAudio(loaded.bundle.directory, references)
  const diagnostics = [...semantics, ...warnings, ...paths, ...audio]

  return {
    ok: diagnostics.every((diagnostic) => diagnostic.severity !== 'error'),
    diagnostics,
  }
}

export { checkAudioPaths, collectAudioReferences, resolveAudioPath } from './audio-paths.js'
export type { AudioReference } from './audio-paths.js'
export { probeAudio, validateAudio } from './audio.js'
export type { AudioCodec, AudioContainer, AudioProbe } from './audio.js'
export { loadBundle } from './bundle.js'
export type { BundleLoadResult, LoadedBundle } from './bundle.js'
export { loadProperties, propertyFor } from './properties.js'
export type { PropertyDefinition, PropertyVocabulary } from './properties.js'
export {
  validateEnvelopes,
  validateIds,
  validateParameters,
  validateReferences,
  validateSegments,
  validateSemantics,
} from './semantic.js'
export { validateWarnings } from './warnings.js'
export {
  createBankValidator,
  createCapabilitiesValidator,
  createProviderValidator,
  loadBankSchema,
  loadCapabilitiesSchema,
  loadProviderSchema,
} from './schema.js'
export { validateStructure } from './structural.js'
export type { StructuralOptions } from './structural.js'
