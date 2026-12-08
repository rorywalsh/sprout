import { copyFileSync, mkdirSync, mkdtempSync, rmSync, writeFileSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { join } from 'node:path'
import { fileURLToPath } from 'node:url'

import { afterAll, describe, expect, it } from 'vitest'

import { EXPECTED_FAILURES, verifyFixtures } from './verify.js'

const fixtures = fileURLToPath(new URL('../../../conformance/fixtures/', import.meta.url))
const temporary: string[] = []

const makeTemporary = (): string => {
  const directory = mkdtempSync(join(tmpdir(), 'sprout-verify-'))
  temporary.push(directory)
  return directory
}

afterAll(() => {
  for (const directory of temporary) rmSync(directory, { recursive: true, force: true })
})

describe('fixture verification', () => {
  it('accepts every current fixture bundle against its expectation', () => {
    const result = verifyFixtures(fixtures)

    expect(result.failures).toEqual([])
    expect(result.validations.length).toBeGreaterThan(20)
  })

  it('classifies every top-level expected failure', () => {
    const failing = verifyFixtures(fixtures)
      .validations.filter(
        (validation) => validation.expectedFailure && !validation.id.startsWith('invalid/'),
      )
      .map((validation) => validation.id)
      .sort()

    expect(failing).toEqual(Object.keys(EXPECTED_FAILURES).sort())
  })

  it('flags an unexpected validation failure', () => {
    const root = makeTemporary()
    mkdirSync(join(root, 'broken'))
    writeFileSync(
      join(root, 'broken', 'bank.json'),
      JSON.stringify({
        schemaVersion: '2.0.0',
        bankId: 'fixture_broken',
        name: 'Broken',
        events: [{ id: 'evt', name: 'Event', type: 'action', layers: [] }],
      }),
    )

    const result = verifyFixtures(root)

    expect(result.failures.some((failure) => failure.startsWith('broken:'))).toBe(true)
  })

  it('flags a scripted fixture without expected.json', () => {
    const root = makeTemporary()
    mkdirSync(join(root, 'scripted'))

    for (const file of ['bank.json', 'script.json']) {
      copyFileSync(join(fixtures, 'action-shuffle', file), join(root, 'scripted', file))
    }
    mkdirSync(join(root, 'scripted', 'audio'))
    copyFileSync(
      join(fixtures, 'action-shuffle', 'audio', 'tone.wav'),
      join(root, 'scripted', 'audio', 'tone.wav'),
    )

    const result = verifyFixtures(root)

    expect(result.failures).toContain('scripted: script.json has no expected.json')
  })
})
