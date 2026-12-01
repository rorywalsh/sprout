import { fileURLToPath } from 'node:url'

import { describe, expect, it } from 'vitest'

import { runFixture } from './index.js'

const fixture = (name: string): string =>
  fileURLToPath(new URL(`../../../conformance/fixtures/${name}`, import.meta.url))

describe('conformance runner', () => {
  it.each(['action-shuffle', 'timeline-loop', 'timeline-jump'])('passes %s', async (name) => {
    const result = await runFixture(fixture(name))

    expect(result.differences).toEqual([])
    expect(result.ok).toBe(true)
  })
})
