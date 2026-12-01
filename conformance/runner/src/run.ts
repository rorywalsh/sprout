import { existsSync, readFileSync, writeFileSync } from 'node:fs'
import { basename, join } from 'node:path'

import type { Bank } from '@sprout/core'
import type { Observation } from '@sprout/player'

import { executeScript } from './execute.js'
import type { FixtureScript } from './execute.js'

export interface FixtureCase {
  /** Directory name under `conformance/fixtures/`, for example `action-shuffle`. */
  readonly id: string
  readonly directory: string
}

export interface FixtureResult {
  readonly id: string
  readonly directory: string
  readonly ok: boolean
  readonly actual: readonly Observation[]
  readonly expected: readonly Observation[]
  readonly differences: readonly string[]
}

export interface RunOptions {
  /** Rewrite expected.json from the observed log. */
  readonly update?: boolean
}

const readJson = <T>(path: string): T => JSON.parse(readFileSync(path, 'utf8')) as T

const compare = (expected: readonly Observation[], actual: readonly Observation[]): string[] => {
  const differences: string[] = []

  if (expected.length !== actual.length) {
    differences.push(`expected ${expected.length} observation(s), got ${actual.length}`)
  }

  const length = Math.max(expected.length, actual.length)

  for (let index = 0; index < length && differences.length < 6; index += 1) {
    const left = expected[index]
    const right = actual[index]
    if (JSON.stringify(left) !== JSON.stringify(right)) {
      differences.push(
        `#${index}: expected ${left === undefined ? '<missing>' : JSON.stringify(left)}; got ${
          right === undefined ? '<missing>' : JSON.stringify(right)
        }`,
      )
    }
  }

  return differences
}

/**
 * Run one fixture directory and compare its observation log with expected.json.
 * The bundle is read directly; fixtures are validated separately by the CLI.
 */
export function runFixture(directory: string, options: RunOptions = {}): FixtureResult {
  const id = basename(directory)
  const bank = readJson<Bank>(join(directory, 'bank.json'))
  const script = readJson<FixtureScript>(join(directory, 'script.json'))
  const expectedPath = join(directory, 'expected.json')

  const actual = executeScript(bank, script)

  if (options.update === true) {
    writeFileSync(expectedPath, `${JSON.stringify(actual, null, 2)}\n`)
  }

  if (!existsSync(expectedPath)) {
    throw new Error(`Missing expected.json in ${directory}. Run with --update to create it.`)
  }

  const expected = readJson<Observation[]>(expectedPath)
  const differences = options.update === true ? [] : compare(expected, actual)

  return {
    id,
    directory,
    ok: differences.length === 0,
    actual,
    expected,
    differences,
  }
}
