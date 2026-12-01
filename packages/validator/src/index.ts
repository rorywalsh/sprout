import type { Bank, Diagnostic } from '@sprout/core'

import { checkAudioPaths } from './audio-paths.js'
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

  const semantic = checkAudioPaths(loaded.bundle.document as Bank)

  return {
    ok: semantic.every((diagnostic) => diagnostic.severity !== 'error'),
    diagnostics: semantic,
  }
}

export { checkAudioPaths, resolveAudioPath } from './audio-paths.js'
export { loadBundle } from './bundle.js'
export type { BundleLoadResult, LoadedBundle } from './bundle.js'
export { createBankValidator, loadBankSchema } from './schema.js'
export { validateStructure } from './structural.js'
export type { StructuralOptions } from './structural.js'
