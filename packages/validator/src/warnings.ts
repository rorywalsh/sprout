import { toJsonPointer } from '@sprout/core'
import type { Bank, Diagnostic, Envelope, Parameter } from '@sprout/core'

const warning = (code: string, pointer: string, message: string, hint?: string): Diagnostic => ({
  code,
  severity: 'warning',
  pointer,
  message,
  ...(hint === undefined ? {} : { hint }),
})

const nonPositiveExp = (envelope: Envelope): boolean =>
  envelope.points.some((point, index) => {
    const next = envelope.points[index + 1]
    if (next === undefined) return false
    const curve = point.curve ?? 'linear'
    return curve === 'exp' && (point.value <= 0 || next.value <= 0)
  })

/** Authoring smells that should not fail a build (spec.md T031). */
export function validateWarnings(bank: Bank): Diagnostic[] {
  const diagnostics: Diagnostic[] = []

  const checkParameter = (parameter: Parameter, pointer: string): void => {
    if (parameter.target === undefined) {
      diagnostics.push(
        warning(
          'PAR_NO_TARGET',
          pointer,
          `Parameter "${parameter.name}" has no target; its value drives nothing.`,
          'Add a target, or remove the parameter.',
        ),
      )
    }

    if (parameter.envelope !== undefined && nonPositiveExp(parameter.envelope)) {
      diagnostics.push(
        warning(
          'ENV_EXP_NONPOSITIVE',
          `${pointer}/envelope`,
          `Parameter "${parameter.name}" uses an exp curve across a non-positive value; it falls back to linear.`,
          'Exp interpolation requires both endpoint values to be greater than zero (spec.md ENV-3).',
        ),
      )
    }
  }

  ;(bank.parameters ?? []).forEach((parameter, index) => {
    checkParameter(parameter, toJsonPointer(['parameters', index]))

    if (parameter.target !== undefined && parameter.target.scope !== 'bank') {
      diagnostics.push(
        warning(
          'PAR_BANK_TARGET_AMBIGUOUS',
          toJsonPointer(['parameters', index, 'target']),
          `Bank parameter "${parameter.name}" targets scope "${parameter.target.scope}", which is ambiguous across events.`,
          'Bank-scoped parameters should target bank properties; event parameters should own object targets (spec.md PAR-4).',
        ),
      )
    }
  })

  bank.events.forEach((event, eventIndex) => {
    const pointer = (tail: ReadonlyArray<string | number>): string =>
      toJsonPointer(['events', eventIndex, ...tail])

    const usedGroups = new Set(
      event.layers.map((layer) => layer.groupId).filter((id): id is string => id !== undefined),
    )

    ;(event.groups ?? []).forEach((group, index) => {
      if (!usedGroups.has(group.id)) {
        diagnostics.push(
          warning(
            'GRP_UNUSED',
            pointer(['groups', index]),
            `Group "${group.id}" has no layers routed to it.`,
            'Route a layer with groupId, or remove the group.',
          ),
        )
      }
    })

    ;(event.parameters ?? []).forEach((parameter, index) => {
      checkParameter(parameter, pointer(['parameters', index]))

      const target = parameter.target
      if (target?.scope !== 'layer' || target.property !== 'spawnRate') return

      const layer = event.layers.find((candidate) => candidate.id === target.layerId)
      if (layer !== undefined && layer.scatter === undefined) {
        diagnostics.push(
          warning(
            'PAR_SPAWN_RATE_NOT_SCATTER',
            `${pointer(['parameters', index])}/target/property`,
            `Parameter "${parameter.name}" targets spawnRate on layer "${layer.id}", which is not a scatter layer.`,
            'spawnRate only affects scatter layers (spec.md SCT-8).',
          ),
        )
      }
    })

    event.layers.forEach((layer, layerIndex) => {
      const playlist = layer.playlist
      if (playlist === undefined) return
      if ((playlist.cooldownSec ?? 0) > 0 && playlist.items.length === 1) {
        diagnostics.push(
          warning(
            'PLA_COOLDOWN_SINGLE_ITEM',
            pointer(['layers', layerIndex, 'playlist', 'cooldownSec']),
            `Playlist cooldown on a single-item pool never has an alternative to choose.`,
            'Add variations, or remove the cooldown (spec.md PLA-10).',
          ),
        )
      }
    })
  })

  return diagnostics
}

const seconds = (value: number): string => `${value.toFixed(2)} s`

/**
 * Duration warnings that need the probed audio files: a layer shorter than its
 * source (LAY-7) and concurrent items with different lengths (Q7).
 */
export function validateDurationWarnings(
  bank: Bank,
  durations: ReadonlyMap<string, number>,
): Diagnostic[] {
  const diagnostics: Diagnostic[] = []

  bank.events.forEach((event, eventIndex) => {
    event.layers.forEach((layer, layerIndex) => {
      const pointer = toJsonPointer(['events', eventIndex, 'layers', layerIndex])
      const sources =
        layer.audio !== undefined
          ? [layer.audio]
          : (layer.playlist?.items.map((item) => item.audio) ??
            layer.scatter?.items.map((item) => item.audio) ??
            [])

      if (layer.duration !== undefined && layer.duration > 0) {
        let longest: { path: string; duration: number } | undefined

        for (const path of sources) {
          const duration = durations.get(path)
          if (duration !== undefined && (longest === undefined || duration > longest.duration)) {
            longest = { path, duration }
          }
        }

        if (longest !== undefined && longest.duration > layer.duration + 0.001) {
          diagnostics.push(
            warning(
              'LAY_DURATION_TRUNCATED',
              `${pointer}/duration`,
              `Layer "${layer.id}" lasts ${seconds(layer.duration)} but "${longest.path}" is ${seconds(longest.duration)}; the audio will be truncated (LAY-7).`,
              'Shorten the source, extend layer.duration, or remove the duration to play the full file.',
            ),
          )
        }
      }

      const playlist = layer.playlist
      if (playlist?.mode !== 'concurrent' || playlist.items.length < 2) return

      const measured = playlist.items
        .map((item) => ({ id: item.id, duration: durations.get(item.audio) ?? 0 }))
        .filter((item) => item.duration > 0)

      if (measured.length < 2) return

      const shortest = measured.reduce((left, right) =>
        right.duration < left.duration ? right : left,
      )
      const longest = measured.reduce((left, right) =>
        right.duration > left.duration ? right : left,
      )

      if (longest.duration - shortest.duration > 0.05) {
        diagnostics.push(
          warning(
            'PLA_CONCURRENT_UNEQUAL',
            `${pointer}/playlist/items`,
            `Concurrent items differ in length: "${shortest.id}" is ${seconds(shortest.duration)} and "${longest.id}" is ${seconds(longest.duration)} (Q7).`,
            'Trim them to the same length, or set a layer duration to truncate all evenly.',
          ),
        )
      }
    })
  })

  return diagnostics
}
