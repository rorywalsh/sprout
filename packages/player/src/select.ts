import type { Playlist, PlaylistItem, PlaylistMode } from '@sprout/core'

import type { Rng } from './random.js'

/** Selector arguments passed to one action trigger (PLA-8…PLA-11). */
export type SelectorArguments = Readonly<Record<string, string>>

export interface ResolvedPlaylist {
  readonly items: readonly PlaylistItem[]
  /** Stable selection-state suffix; empty for ungrouped playlists. */
  readonly groupKey: string
  /** Requested selector value that did not match a group, if any. */
  readonly fallbackFrom?: string
}

/**
 * Resolve a playlist's eligible items for one trigger (PLA-9). Group fallback is
 * deterministic: requested group → defaultGroup → ungrouped items → no selection.
 */
export function resolvePlaylistItems(
  playlist: Playlist,
  selectors?: SelectorArguments,
): ResolvedPlaylist {
  const all = playlist.items
  if (playlist.selector === undefined) {
    return { items: all, groupKey: '' }
  }

  const groups = new Set(
    all.map((item) => item.group).filter((group): group is string => group !== undefined),
  )
  const requested = selectors?.[playlist.selector]
  const fallbackFrom =
    requested !== undefined && requested !== '' && !groups.has(requested) ? requested : undefined

  if (requested !== undefined && requested !== '' && groups.has(requested)) {
    return {
      items: all.filter((item) => item.group === requested),
      groupKey: requested,
    }
  }

  if (playlist.defaultGroup !== undefined && groups.has(playlist.defaultGroup)) {
    return {
      items: all.filter((item) => item.group === playlist.defaultGroup),
      groupKey: playlist.defaultGroup,
      ...(fallbackFrom === undefined ? {} : { fallbackFrom }),
    }
  }

  const ungrouped = all.filter((item) => item.group === undefined)
  if (ungrouped.length > 0) {
    return {
      items: ungrouped,
      groupKey: '',
      ...(fallbackFrom === undefined ? {} : { fallbackFrom }),
    }
  }

  return {
    items: [],
    groupKey: '',
    ...(fallbackFrom === undefined ? {} : { fallbackFrom }),
  }
}

/** Selection state is shared per event, layer and resolved group (PLA-10). */
export function selectionStateKey(eventId: string, layerId: string, groupKey: string): string {
  return groupKey === '' ? `${eventId}/${layerId}` : `${eventId}/${layerId}/${groupKey}`
}

/**
 * Per-(event, layer) selection memory. Lives for the runtime's lifetime so shuffle
 * and scatter cooldown survive across triggers (spec.md PLA-6).
 */
export interface SelectionState {
  readonly lastPickId?: string
  readonly shuffleOrder: readonly string[]
  readonly roundRobinIndex: number
  readonly lastStart: Readonly<Record<string, number>>
}

export const initialSelectionState: SelectionState = {
  shuffleOrder: [],
  roundRobinIndex: 0,
  lastStart: {},
}

export interface SelectionRequest {
  readonly items: readonly PlaylistItem[]
  readonly mode: PlaylistMode
  readonly avoidImmediateRepeat?: boolean | undefined
  /** Scatter item cooldown; variation pools leave this at 0. */
  readonly cooldownSec?: number | undefined
  /** Event timeline position in seconds, used for scatter cooldown windows. */
  readonly now: number
}

export interface SelectionResult {
  readonly picks: readonly PlaylistItem[]
  readonly state: SelectionState
  /** True when every scatter candidate was cooling down and cooldown was ignored (SCT-9). */
  readonly cooldownOverridden: boolean
}

const weightOf = (item: PlaylistItem): number => item.weight ?? 1

const cooldownOf = (fallback: number | undefined): number => fallback ?? 0

const isCooling = (
  state: SelectionState,
  item: PlaylistItem,
  request: SelectionRequest,
): boolean => {
  const last = state.lastStart[item.id]
  return last !== undefined && last + cooldownOf(request.cooldownSec) > request.now
}

const weightedPick = (items: readonly PlaylistItem[], rng: Rng): PlaylistItem => {
  const total = items.reduce((sum, item) => sum + weightOf(item), 0)
  if (total <= 0) return items[0]!

  let remaining = rng.next() * total
  for (const item of items) {
    remaining -= weightOf(item)
    if (remaining < 0) return item
  }

  return items[items.length - 1]!
}

const weightedOrder = (items: readonly PlaylistItem[], rng: Rng): string[] => {
  const pool = [...items]
  const order: string[] = []

  while (pool.length > 0) {
    const picked = weightedPick(pool, rng)
    order.push(picked.id)
    pool.splice(pool.indexOf(picked), 1)
  }

  return order
}

const eligible = (
  state: SelectionState,
  request: SelectionRequest,
): { items: PlaylistItem[]; overridden: boolean } => {
  const available = request.items.filter((item) => !isCooling(state, item, request))
  if (available.length > 0) return { items: available, overridden: false }
  return { items: [...request.items], overridden: request.items.length > 0 }
}

const withoutRepeat = (
  items: readonly PlaylistItem[],
  lastPickId: string | undefined,
  enabled: boolean,
): readonly PlaylistItem[] => {
  if (!enabled || lastPickId === undefined || items.length <= 1) return items

  const filtered = items.filter((item) => item.id !== lastPickId)
  return filtered.length > 0 ? filtered : items
}

const withPicks = (
  state: SelectionState,
  picks: readonly PlaylistItem[],
  now: number,
  extra: Partial<SelectionState> = {},
): SelectionState => {
  const lastStart = { ...state.lastStart }
  for (const pick of picks) lastStart[pick.id] = now

  const base: SelectionState = { ...state, ...extra, lastStart }
  if (picks.length === 0) return base

  return { ...base, lastPickId: picks[picks.length - 1]!.id }
}

/**
 * Choose variations for one trigger or one scatter spawn.
 *
 * `concurrent` returns every item; the other modes return one. Scatter cooldown
 * is best effort: when everything is cooling, the request is honoured with the
 * override flag set (SCT-9).
 */
export function selectVariations(
  state: SelectionState,
  request: SelectionRequest,
  rng: Rng,
): SelectionResult {
  const items = request.items
  if (items.length === 0) return { picks: [], state, cooldownOverridden: false }

  if (request.mode === 'concurrent') {
    return {
      picks: items,
      state: withPicks(state, items, request.now),
      cooldownOverridden: false,
    }
  }

  if (request.mode === 'round_robin') {
    const count = items.length
    const start = ((state.roundRobinIndex % count) + count) % count

    let picked: PlaylistItem | undefined
    let pickedIndex = start

    for (let offset = 0; offset < count; offset += 1) {
      const index = (start + offset) % count
      const candidate = items[index]!
      if (!isCooling(state, candidate, request)) {
        picked = candidate
        pickedIndex = index
        break
      }
    }

    const overridden = picked === undefined
    const choice = picked ?? items[start]!
    const nextIndex = (pickedIndex + 1) % count

    return {
      picks: [choice],
      state: withPicks(state, [choice], request.now, { roundRobinIndex: nextIndex }),
      cooldownOverridden: overridden,
    }
  }

  const available = eligible(state, request)
  const pool = withoutRepeat(
    available.items,
    state.lastPickId,
    request.avoidImmediateRepeat ?? true,
  )

  if (request.mode === 'random') {
    const choice = weightedPick(pool, rng)
    return {
      picks: [choice],
      state: withPicks(state, [choice], request.now),
      cooldownOverridden: available.overridden,
    }
  }

  // shuffle: consume from the current order, dropping cooled or removed items.
  const byId = new Map(items.map((item) => [item.id, item]))
  let remaining = state.shuffleOrder.filter((id) => {
    const item = byId.get(id)
    return item !== undefined && !isCooling(state, item, request)
  })

  if (remaining.length === 0) {
    const order = weightedOrder(available.items, rng)
    if (order.length > 1 && order[0] === state.lastPickId) order.push(order.shift()!)
    remaining = order
  }

  const id = remaining[0]!
  const choice = byId.get(id) ?? weightedPick(pool, rng)

  return {
    picks: [choice],
    state: withPicks(state, [choice], request.now, { shuffleOrder: remaining.slice(1) }),
    cooldownOverridden: available.overridden,
  }
}
