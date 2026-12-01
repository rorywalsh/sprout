import { existsSync, readFileSync, statSync } from 'node:fs'
import { dirname, join, resolve } from 'node:path'

import type { Diagnostic } from '@sprout/core'

export interface LoadedBundle {
  /** Directory that path references are resolved against. */
  readonly directory: string
  readonly bankPath: string
  /** Parsed bank.json; shape is not yet validated. */
  readonly document: unknown
}

export type BundleLoadResult =
  | { readonly ok: true; readonly bundle: LoadedBundle }
  | { readonly ok: false; readonly diagnostics: readonly Diagnostic[] }

const failure = (code: string, message: string, hint?: string): BundleLoadResult => ({
  ok: false,
  diagnostics: [
    {
      code,
      severity: 'error',
      pointer: '',
      message,
      ...(hint === undefined ? {} : { hint }),
    },
  ],
})

/**
 * Resolve a bundle directory (or a bank.json path) and parse it. Structural validation
 * happens separately, in `validateStructure`.
 */
export function loadBundle(target: string): BundleLoadResult {
  const absolute = resolve(target)

  if (!existsSync(absolute)) {
    return failure(
      'BUNDLE_NOT_FOUND',
      `No such file or directory: ${absolute}`,
      'Pass a bundle directory containing bank.json, or the bank.json file itself.',
    )
  }

  const isDirectory = statSync(absolute).isDirectory()
  const bankPath = isDirectory ? join(absolute, 'bank.json') : absolute

  if (!existsSync(bankPath)) {
    return failure(
      'BUNDLE_NO_BANK',
      `No bank.json found in ${absolute}`,
      'A bundle is a directory with bank.json at its root (spec.md BANK-1).',
    )
  }

  let raw: string
  try {
    raw = readFileSync(bankPath, 'utf8')
  } catch (error) {
    return failure('BUNDLE_UNREADABLE', `Could not read ${bankPath}: ${(error as Error).message}`)
  }

  let document: unknown
  try {
    document = JSON.parse(raw)
  } catch (error) {
    return failure(
      'BUNDLE_INVALID_JSON',
      `bank.json is not valid JSON: ${(error as Error).message}`,
    )
  }

  return {
    ok: true,
    bundle: {
      directory: isDirectory ? absolute : dirname(absolute),
      bankPath,
      document,
    },
  }
}
