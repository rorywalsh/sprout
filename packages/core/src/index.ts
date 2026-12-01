/** Format version implemented by these packages. See `spec.md` BANK-2. */
export const FORMAT_VERSION = '1.0.0' as const

export * from './model.js'
export * from './paths.js'

export type Severity = 'error' | 'warning'

/**
 * A single validation or export diagnostic. Codes are stable and documented in
 * `docs/validation-codes.md` (spec.md VAL-2).
 */
export interface Diagnostic {
  readonly code: string
  readonly severity: Severity
  /** JSON pointer to the offending value, for example `/events/0/layers/2`. */
  readonly pointer: string
  readonly message: string
  /** Designer-facing remediation, when one is known. */
  readonly hint?: string
}
