import type { PlaylistItem } from '@sprout/core'
import { describe, expect, it } from 'vitest'

import { createRng } from './random.js'
import {
  initialSelectionState,
  resolvePlaylistItems,
  selectionStateKey,
  selectVariations,
} from './select.js'
import type { SelectionState } from './select.js'

const item = (id: string, overrides: Partial<PlaylistItem> = {}): PlaylistItem => ({
  id,
  audio: `audio/${id}.ogg`,
  ...overrides,
})

describe('playlist selection', () => {
  it('cycles round robin in declared order', () => {
    const items = [item('a'), item('b'), item('c')]
    const rng = createRng(1)
    let state: SelectionState = initialSelectionState
    const ids: string[] = []

    for (let index = 0; index < 6; index += 1) {
      const result = selectVariations(state, { items, mode: 'round_robin', now: index }, rng)
      state = result.state
      ids.push(result.picks[0]!.id)
    }

    expect(ids).toEqual(['a', 'b', 'c', 'a', 'b', 'c'])
  })

  it('deals every variation once per shuffle cycle without boundary repeats', () => {
    const items = [item('a'), item('b'), item('c')]
    const rng = createRng(2)
    let state: SelectionState = initialSelectionState
    const ids: string[] = []

    for (let index = 0; index < 12; index += 1) {
      const result = selectVariations(state, { items, mode: 'shuffle', now: index }, rng)
      state = result.state
      ids.push(result.picks[0]!.id)
    }

    for (let cycle = 0; cycle < 4; cycle += 1) {
      expect(new Set(ids.slice(cycle * 3, cycle * 3 + 3)).size).toBe(3)
    }

    for (let index = 1; index < ids.length; index += 1) {
      expect(ids[index]).not.toBe(ids[index - 1])
    }
  })

  it('respects weights in random mode', () => {
    const items = [item('a', { weight: 1 }), item('b', { weight: 3 })]
    const rng = createRng(3)
    let state: SelectionState = initialSelectionState
    let a = 0
    let b = 0

    for (let index = 0; index < 1000; index += 1) {
      const result = selectVariations(
        state,
        { items, mode: 'random', avoidImmediateRepeat: false, now: index },
        rng,
      )
      state = result.state
      if (result.picks[0]!.id === 'a') a += 1
      else b += 1
    }

    expect(b).toBeGreaterThan(a * 2)
  })

  it('never repeats immediately when asked', () => {
    const items = [item('a'), item('b'), item('c')]
    const rng = createRng(4)
    let state: SelectionState = initialSelectionState
    const ids: string[] = []

    for (let index = 0; index < 200; index += 1) {
      const result = selectVariations(state, { items, mode: 'random', now: index }, rng)
      state = result.state
      ids.push(result.picks[0]!.id)
    }

    for (let index = 1; index < ids.length; index += 1) {
      expect(ids[index]).not.toBe(ids[index - 1])
    }
  })

  it('skips cooling items and reports an override when all are cooling', () => {
    const items = [item('a'), item('b')]
    const rng = createRng(5)
    let state: SelectionState = initialSelectionState

    const first = selectVariations(
      state,
      { items, mode: 'round_robin', cooldownSec: 1, now: 0 },
      rng,
    )
    state = first.state
    expect(first.picks[0]!.id).toBe('a')

    const second = selectVariations(
      state,
      { items, mode: 'round_robin', cooldownSec: 1, now: 0.1 },
      rng,
    )
    state = second.state
    expect(second.picks[0]!.id).toBe('b')
    expect(second.cooldownOverridden).toBe(false)

    const third = selectVariations(
      state,
      { items, mode: 'round_robin', cooldownSec: 1, now: 0.2 },
      rng,
    )
    expect(third.cooldownOverridden).toBe(true)
  })

  it('returns every item in concurrent mode', () => {
    const items = [item('a'), item('b'), item('c')]

    const result = selectVariations(
      initialSelectionState,
      { items, mode: 'concurrent', now: 0 },
      createRng(7),
    )

    expect(result.picks.map((pick) => pick.id)).toEqual(['a', 'b', 'c'])
  })
})

describe('variation groups', () => {
  const grouped = {
    mode: 'round_robin' as const,
    selector: 'surface',
    defaultGroup: 'gravel',
    items: [
      item('g1', { group: 'gravel' }),
      item('g2', { group: 'gravel' }),
      item('c1', { group: 'concrete' }),
      item('w1', { group: 'wood' }),
    ],
  }

  it('filters to the requested group', () => {
    const resolved = resolvePlaylistItems(grouped, { surface: 'concrete' })
    expect(resolved.items.map((entry) => entry.id)).toEqual(['c1'])
    expect(resolved.groupKey).toBe('concrete')
    expect(resolved.fallbackFrom).toBeUndefined()
  })

  it('falls back to the default group when the selector is omitted or unknown', () => {
    expect(resolvePlaylistItems(grouped).items.map((entry) => entry.id)).toEqual(['g1', 'g2'])

    const unknown = resolvePlaylistItems(grouped, { surface: 'metal' })
    expect(unknown.items.map((entry) => entry.id)).toEqual(['g1', 'g2'])
    expect(unknown.fallbackFrom).toBe('metal')
  })

  it('falls back to ungrouped items, then no selection', () => {
    const withUngrouped = {
      ...grouped,
      defaultGroup: undefined,
      items: [...grouped.items, item('u1')],
    }
    expect(
      resolvePlaylistItems(withUngrouped, { surface: 'metal' }).items.map((x) => x.id),
    ).toEqual(['u1'])

    const onlyGrouped = { ...grouped, defaultGroup: undefined }
    expect(resolvePlaylistItems(onlyGrouped, { surface: 'metal' }).items).toEqual([])
  })

  it('keeps selection state separate per group and leaves ungrouped playlists unchanged', () => {
    expect(selectionStateKey('evt', 'lyr', 'gravel')).toBe('evt/lyr/gravel')
    expect(selectionStateKey('evt', 'lyr', '')).toBe('evt/lyr')
    const ungrouped = { ...grouped, selector: undefined, defaultGroup: undefined }
    expect(resolvePlaylistItems(ungrouped, { surface: 'concrete' }).items).toHaveLength(4)
  })
})
