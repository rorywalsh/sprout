import { readFileSync } from 'node:fs'
import { fileURLToPath } from 'node:url'

import type { Bank } from '@sprout/core'
import { describe, expect, it } from 'vitest'

import { createHeadlessRuntime } from './headless.js'

const showcase = (): Bank =>
  JSON.parse(
    readFileSync(
      fileURLToPath(new URL('../../../schema/examples/showcase.bank.json', import.meta.url)),
      'utf8',
    ),
  ) as Bank

describe('headless showcase', () => {
  it('runs the showcase in Node with no audio device', () => {
    const runtime = createHeadlessRuntime(showcase(), { seed: 7 })

    runtime.trigger('evt_footstep_gravel', 0)
    runtime.trigger('evt_footstep_gravel', 1)
    runtime.startTimeline('evt_ambient_rain', 0)
    runtime.advance(9)
    runtime.advance(20)

    const entries = runtime.log.entries

    expect(
      entries.filter(
        (entry) => entry.type === 'variation' && entry.layerId === 'lyr_gravel_scatter',
      ),
    ).toHaveLength(2)
    expect(entries).toContainEqual({ type: 'segment_enter', at: 0, segmentId: 'seg_calm' })
    expect(entries).toContainEqual({ type: 'segment_enter', at: 9, segmentId: 'seg_storm' })
    expect(entries).toContainEqual({ type: 'segment_loop', at: 20, segmentId: 'seg_storm' })
    expect(
      entries.filter((entry) => entry.type === 'spawn' && entry.layerId === 'lyr_drops').length,
    ).toBeGreaterThan(0)
  })
})
