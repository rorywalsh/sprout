import type { PlaylistItem, PlaylistMode } from '@sprout/core'

import type { Rng } from './random.js'

/**
 * Per-(event, layer) selection memory. Lives for the runtime's lifetime so shuffle
 * and cooldown survive across one-shot triggers (spec.md PLA-6).
 */
export interface SelectionState {
  readonly lastPickId?: string
  readonly shuffleOrder: readonly string[]
  readonly roundRobinIndex: number
  readonly lastStart: Readonly<Record<string, number>>
  /** Event time of the last play, used by the global retrigger gap (PLA-11). */
  readonly lastPlayAt?: number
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
  readonly cooldownSec?: number | undefined
  /** Minimum time between any two plays; earlier triggers are silent (PLA-11). */
  readonly retriggerSec?: number | undefined
  /** Event timeline position in seconds, used for cooldown windows. */
  readonly now: number
}

export interface SelectionResult {
  readonly picks: readonly PlaylistItem[]
  readonly state: SelectionState
  /** True when every candidate was cooling down and cooldown was ignored (PLA-9). */
  readonly cooldownOverridden: boolean
  /** True when the global retrigger gap suppressed this trigger (PLA-11). */
  readonly retriggerSkipped: boolean
}

const weightOf = (item: PlaylistItem): number => item.weight ?? 1

const cooldownOf = (item: PlaylistItem, fallback: number | undefined): number =>
  item.cooldownSec ?? fallback ?? 0

const isCooling = (
  state: SelectionState,
  item: PlaylistItem,
  request: SelectionRequest,
): boolean => {
  const last = state.lastStart[item.id]
  return last !== undefined && last + cooldownOf(item, request.cooldownSec) > request.now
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

  return { ...base, lastPickId: picks[picks.length - 1]!.id, lastPlayAt: now }
}

/**
 * Choose variations for one trigger or one scatter spawn.
 *
 * `concurrent` returns every item; the other modes return one. Cooldown is best
 * effort: when everything is cooling, the request is honoured with the override
 * flag set (PLA-9).
 */
export function selectVariations(
  state: SelectionState,
  request: SelectionRequest,
  rng: Rng,
): SelectionResult {
  const items = request.items
  if (items.length === 0) {
    return { picks: [], state, cooldownOverridden: false, retriggerSkipped: false }
  }

  const retriggerSec = request.retriggerSec ?? 0
  if (
    retriggerSec > 0 &&
    state.lastPlayAt !== undefined &&
    request.now < state.lastPlayAt + retriggerSec
  ) {
    return { picks: [], state, cooldownOverridden: false, retriggerSkipped: true }
  }

  if (request.mode === 'concurrent') {
    return {
      picks: items,
      state: withPicks(state, items, request.now),
      cooldownOverridden: false,
      retriggerSkipped: false,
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
      retriggerSkipped: false,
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
      retriggerSkipped: false,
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
    retriggerSkipped: false,
  }
}
