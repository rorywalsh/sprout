import { existsSync, readdirSync, readFileSync, statSync } from 'node:fs'
import { basename, join, resolve } from 'node:path'

import { validate } from '@sprout/validator'

/** Bundles that must fail validation, and the code each one is meant to prove. */
export const EXPECTED_FAILURES: Readonly<Record<string, readonly string[]>> = {
  'bad-wav': ['AUDIO_INVALID_FORMAT'],
  'container-mismatch': ['AUDIO_CONTAINER_MISMATCH'],
  'duplicate-target': ['PAR_DUPLICATE_TARGET'],
  'missing-audio': ['BANK_AUDIO_MISSING'],
  'unsupported-codec': ['AUDIO_UNSUPPORTED_CODEC'],
}

export type DiagnosticSeverity = 'error' | 'warning'

export interface InvalidCase {
  readonly code: string
  readonly severity: DiagnosticSeverity
  /** Validation target relative to the case directory; defaults to the directory. */
  readonly target?: string
}

export interface FixtureValidation {
  readonly id: string
  readonly ok: boolean
  readonly expectedFailure: boolean
  readonly codes: readonly string[]
  readonly code?: string
  readonly severity?: DiagnosticSeverity
}

export interface VerifyResult {
  readonly validations: readonly FixtureValidation[]
  readonly failures: readonly string[]
}

const describe = (codes: readonly string[]): string =>
  codes.length === 0 ? 'no diagnostics' : codes.join(', ')

const directoriesIn = (directory: string): string[] =>
  readdirSync(directory)
    .map((entry) => join(directory, entry))
    .filter((entry) => statSync(entry).isDirectory())
    .sort()

/**
 * Validate every bundle under `root`. Valid fixtures must load cleanly; fixtures in
 * `EXPECTED_FAILURES` must fail with the listed code. `invalid/<CODE>/` cases declare
 * their expected code and severity in `case.json`, so a new diagnostic without a case
 * is visible during review, and a case that stops producing its code breaks CI.
 */
export function verifyFixtures(root: string): VerifyResult {
  const validations: FixtureValidation[] = []
  const failures: string[] = []

  const check = (
    id: string,
    target: string,
    expectedCode: string,
    severity: DiagnosticSeverity,
  ): void => {
    const result = validate(target)
    const codes = [...new Set(result.diagnostics.map((diagnostic) => diagnostic.code))]

    validations.push({
      id,
      ok: result.ok,
      expectedFailure: true,
      codes,
      code: expectedCode,
      severity,
    })

    if (!codes.includes(expectedCode)) {
      failures.push(`${id}: expected ${expectedCode}, got ${describe(codes)}`)
    }

    if (severity === 'warning' && !result.ok) {
      failures.push(`${id}: warning case must still validate, got ${describe(codes)}`)
    }

    if (severity === 'error' && result.ok) {
      failures.push(`${id}: expected validation to fail with ${expectedCode}`)
    }
  }

  for (const directory of directoriesIn(root)) {
    if (basename(directory) === 'invalid') continue

    if (!existsSync(join(directory, 'bank.json'))) continue

    const id = basename(directory)
    const result = validate(directory)
    const codes = [...new Set(result.diagnostics.map((diagnostic) => diagnostic.code))]
    const expected = EXPECTED_FAILURES[id]

    validations.push({
      id,
      ok: result.ok,
      expectedFailure: expected !== undefined,
      codes,
    })

    if (expected !== undefined) {
      if (result.ok) {
        failures.push(`${id}: expected validation to fail (${expected.join(', ')})`)
      }

      for (const code of expected) {
        if (!codes.includes(code)) failures.push(`${id}: expected ${code}, got ${describe(codes)}`)
      }
    } else if (!result.ok) {
      failures.push(`${id}: unexpected validation failure (${describe(codes)})`)
    }

    if (
      existsSync(join(directory, 'script.json')) &&
      !existsSync(join(directory, 'expected.json'))
    ) {
      failures.push(`${id}: script.json has no expected.json`)
    }
  }

  const invalidRoot = join(root, 'invalid')
  if (existsSync(invalidRoot)) {
    for (const directory of directoriesIn(invalidRoot)) {
      const casePath = join(directory, 'case.json')
      if (!existsSync(casePath)) {
        failures.push(`invalid/${basename(directory)}: missing case.json`)
        continue
      }

      let testCase: InvalidCase
      try {
        testCase = JSON.parse(readFileSync(casePath, 'utf8')) as InvalidCase
      } catch {
        failures.push(`invalid/${basename(directory)}: unreadable case.json`)
        continue
      }

      const target = testCase.target === undefined ? directory : resolve(directory, testCase.target)
      check(`invalid/${basename(directory)}`, target, testCase.code, testCase.severity)
    }
  }

  return { validations, failures }
}
