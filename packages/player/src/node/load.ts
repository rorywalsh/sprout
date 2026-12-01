import type { Bank, Diagnostic } from '@sprout/core'
import { loadBundle, validate } from '@sprout/validator'

export class BankLoadError extends Error {
  readonly diagnostics: readonly Diagnostic[]

  constructor(diagnostics: readonly Diagnostic[]) {
    const errors = diagnostics.filter((diagnostic) => diagnostic.severity === 'error').length
    super(`Bank failed validation with ${errors} error(s).`)
    this.name = 'BankLoadError'
    this.diagnostics = diagnostics
  }
}

export interface LoadedBank {
  readonly bank: Bank
  readonly directory: string
  /** Warnings from validation; they did not prevent loading. */
  readonly warnings: readonly Diagnostic[]
}

/**
 * Load and validate a bundle directory in Node (tests, headless runner, tools).
 * Browser loading uses fetch instead and lands with the demo page (T049).
 */
export function loadBankFromDirectory(directory: string): LoadedBank {
  const result = validate(directory)

  if (!result.ok) throw new BankLoadError(result.diagnostics)

  const loaded = loadBundle(directory)
  if (!loaded.ok) throw new BankLoadError(loaded.diagnostics)

  return {
    bank: loaded.bundle.document as Bank,
    directory: loaded.bundle.directory,
    warnings: result.diagnostics.filter((diagnostic) => diagnostic.severity === 'warning'),
  }
}
