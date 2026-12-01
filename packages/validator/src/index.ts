import type { Diagnostic } from '@sprout/core'

export interface ValidationResult {
  readonly ok: boolean
  readonly diagnostics: readonly Diagnostic[]
}

/**
 * Validate a bundle directory. Placeholder until T025; see `spec.md` VAL-1…VAL-6.
 */
export function validate(_bundlePath: string): ValidationResult {
  throw new Error('validate() is not implemented yet (see tasks.md T025)')
}
