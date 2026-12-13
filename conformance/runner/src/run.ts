import { existsSync, readFileSync, writeFileSync } from 'node:fs'
import { basename, join, resolve } from 'node:path'

import type { Bank } from '@sprout/core'
import type { Observation } from '@sprout/player'

import type { BankAdapter, CapabilityProfile } from './adapter.js'
import { executeScript } from './execute.js'
import type { FixtureScript } from './execute.js'
import { checkProfile, requiredCapabilities } from './profile.js'
import { createReferenceAdapter } from './reference.js'

export type AdapterFactory = () => BankAdapter | Promise<BankAdapter>

export interface FixtureCase {
  /** Directory name under `conformance/fixtures/`, for example `action-shuffle`. */
  readonly id: string
  readonly directory: string
}

export interface FixtureResult {
  readonly id: string
  readonly directory: string
  readonly ok: boolean
  readonly skipped?: boolean
  readonly reason?: string
  readonly error?: string
  readonly actual: readonly Observation[]
  readonly expected: readonly Observation[]
  readonly differences: readonly string[]
}

export interface RunOptions {
  /** Rewrite expected.json from the observed log. Reference adapter only. */
  readonly update?: boolean
  /** Adapter under test; defaults to the headless reference runtime. */
  readonly adapter?: AdapterFactory
  /** Optional capability profile; fixtures outside it are skipped. */
  readonly profile?: CapabilityProfile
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
 * Run one fixture directory against an adapter and compare its observation log with
 * expected.json. The bundle is read directly; fixtures are validated separately by the CLI.
 */
export async function runFixture(
  directory: string,
  options: RunOptions = {},
): Promise<FixtureResult> {
  const id = basename(directory)
  const bundle = resolve(directory)
  const bank = readJson<Bank>(join(bundle, 'bank.json'))
  const script = readJson<FixtureScript>(join(bundle, 'script.json'))
  const expectedPath = join(bundle, 'expected.json')

  if (options.update === true && options.adapter !== undefined) {
    throw new Error('--update regenerates from the reference runtime and cannot use --adapter.')
  }

  const makeAdapter = options.adapter ?? createReferenceAdapter
  const adapter = await makeAdapter()

  if (options.profile !== undefined) {
    const capabilities = await adapter.capabilities()
    const checked = checkProfile(requiredCapabilities(bank), options.profile, capabilities)
    if (checked.skipped) {
      return {
        id,
        directory,
        ok: true,
        skipped: true,
        reason: checked.message,
        actual: [],
        expected: [],
        differences: [],
      }
    }
    if (!checked.ok) {
      return {
        id,
        directory,
        ok: false,
        error: checked.message,
        actual: [],
        expected: [],
        differences: [checked.message],
      }
    }
  }

  const actual = await executeScript(bank, script, adapter, {
    bundle,
    ...(options.profile === undefined ? {} : { profile: options.profile }),
  })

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
