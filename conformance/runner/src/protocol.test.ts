import { readFileSync } from 'node:fs'
import { join } from 'node:path'
import { fileURLToPath } from 'node:url'

import type { Bank } from '@sprout/core'
import type { Observation } from '@sprout/player'
import { describe, expect, it } from 'vitest'

import type { AdapterCapabilities, AdapterLoadOptions, BankAdapter } from './adapter.js'
import { createJsonLinesAdapter } from './jsonl.js'
import { createReferenceAdapter } from './reference.js'
import { runFixture } from './run.js'

const fixtures = fileURLToPath(new URL('../test/fixtures/', import.meta.url))
const trivial = join(fixtures, 'trivial')
const echoAdapter = fileURLToPath(new URL('../test/adapters/echo-adapter.mjs', import.meta.url))

/** In-process stub: proves the TypeScript interface, independent of runtime behaviour. */
class StubAdapter implements BankAdapter {
  private expected: Observation[] = []

  load(_bank: Bank, options: AdapterLoadOptions): void {
    this.expected = JSON.parse(
      readFileSync(join(options.bundle, 'expected.json'), 'utf8'),
    ) as Observation[]
  }

  trigger(): void {}
  startTimeline(): void {}
  stop(): void {}
  gotoSegment(): void {}
  setParameter(): void {}
  advance(): void {}

  capabilities(): AdapterCapabilities {
    return { codecs: ['wav'], standardFx: [], providers: [] }
  }

  takeLog(): Observation[] {
    return [...this.expected]
  }
}

const jsonLinesStub = (): BankAdapter =>
  createJsonLinesAdapter({
    command: `${JSON.stringify(process.execPath)} ${JSON.stringify(echoAdapter)}`,
  })

describe('adapter protocol', () => {
  it('passes the trivial fixture with the reference adapter', async () => {
    const result = await runFixture(trivial, { adapter: createReferenceAdapter })

    expect(result.differences).toEqual([])
    expect(result.actual).toHaveLength(1)
  })

  it('passes the trivial fixture with an in-process stub adapter', async () => {
    const result = await runFixture(trivial, { adapter: () => new StubAdapter() })

    expect(result.differences).toEqual([])
    expect(result.ok).toBe(true)
  })

  it('passes the trivial fixture with a JSON-lines stub adapter', async () => {
    const result = await runFixture(trivial, { adapter: jsonLinesStub })

    expect(result.differences).toEqual([])
    expect(result.ok).toBe(true)
  })

  it('reports differences from an adapter that emits the wrong log', async () => {
    class EmptyAdapter extends StubAdapter {
      override takeLog(): Observation[] {
        return []
      }
    }

    const result = await runFixture(trivial, { adapter: () => new EmptyAdapter() })

    expect(result.ok).toBe(false)
    expect(result.differences.length).toBeGreaterThan(0)
  })

  it('refuses --update with an external adapter', async () => {
    await expect(
      runFixture(trivial, { update: true, adapter: () => new StubAdapter() }),
    ).rejects.toThrow(/cannot use --adapter/)
  })

  it('surfaces a failing adapter process as an error', async () => {
    const adapter = createJsonLinesAdapter({
      command: `${JSON.stringify(process.execPath)} -e "process.exit(3)"`,
    })

    await expect(adapter.load({} as Bank, { seed: 1, bundle: trivial })).rejects.toThrow(
      /exited|failed to start/,
    )
  })
})
