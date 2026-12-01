import { readdirSync, readFileSync } from 'node:fs'
import { join } from 'node:path'
import { fileURLToPath } from 'node:url'

import { describe, expect, it } from 'vitest'

const root = fileURLToPath(new URL('../../../', import.meta.url))
const docs = join(root, 'docs', 'validation-codes.md')
const invalid = join(root, 'conformance', 'fixtures', 'invalid')

/**
 * BANK_PATH_INVALID cannot be reached through `validate()`: the schema path pattern
 * rejects the value before the semantic path check runs. It is covered directly in
 * packages/validator/src/audio-paths.test.ts.
 */
const DIRECT_ONLY = ['BANK_PATH_INVALID']

const documentedCodes = (): string[] =>
  [...readFileSync(docs, 'utf8').matchAll(/^\| `([A-Z0-9_]+)`/gm)].map((match) => match[1]!)

const fixtureCodes = (): string[] =>
  readdirSync(invalid)
    .map(
      (entry) =>
        JSON.parse(readFileSync(join(invalid, entry, 'case.json'), 'utf8')) as {
          code: string
        },
    )
    .map((testCase) => testCase.code)

describe('diagnostic coverage', () => {
  it('has a fixture or direct test for every documented code (T034)', () => {
    const covered = [...fixtureCodes(), ...DIRECT_ONLY].sort()
    const documented = documentedCodes().sort()

    expect(new Set(covered).size).toBe(covered.length)
    expect(covered).toEqual(documented)
  })

  it('names each fixture directory after its code', () => {
    for (const entry of readdirSync(invalid)) {
      const testCase = JSON.parse(readFileSync(join(invalid, entry, 'case.json'), 'utf8')) as {
        code: string
      }
      expect(entry).toBe(testCase.code)
    }
  })
})
