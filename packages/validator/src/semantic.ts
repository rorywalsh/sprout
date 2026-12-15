import { toJsonPointer } from '@sprout/core'
import type {
  Bank,
  Diagnostic,
  Envelope,
  Event,
  Parameter,
  ParameterTarget,
  Segment,
} from '@sprout/core'

import { loadProperties, propertyFor } from './properties.js'

const error = (code: string, pointer: string, message: string, hint?: string): Diagnostic => ({
  code,
  severity: 'error',
  pointer,
  message,
  ...(hint === undefined ? {} : { hint }),
})

const parameterPointer = (eventIndex: number, index: number): string =>
  toJsonPointer(['events', eventIndex, 'parameters', index])

const bankParameterPointer = (index: number): string => toJsonPointer(['parameters', index])

const duplicate = (
  diagnostics: Diagnostic[],
  seen: Set<string>,
  id: string,
  pointer: string,
  code: string,
  kind: string,
): void => {
  if (seen.has(id)) {
    diagnostics.push(
      error(
        code,
        pointer,
        `Duplicate ${kind} "${id}".`,
        'Ids must be unique within their scope (spec.md BANK-9).',
      ),
    )
    return
  }
  seen.add(id)
}

/** Event, layer, group, FX, item, segment and parameter identity (BANK-9). */
export function validateIds(bank: Bank): Diagnostic[] {
  const diagnostics: Diagnostic[] = []

  const eventIds = new Set<string>()
  bank.events.forEach((event, index) => {
    duplicate(
      diagnostics,
      eventIds,
      event.id,
      toJsonPointer(['events', index, 'id']),
      'BANK_DUPLICATE_EVENT_ID',
      'event id',
    )
  })

  bank.events.forEach((event, eventIndex) => {
    const pointer = (tail: ReadonlyArray<string | number>): string =>
      toJsonPointer(['events', eventIndex, ...tail])

    const layerIds = new Set<string>()
    event.layers.forEach((layer, index) => {
      duplicate(
        diagnostics,
        layerIds,
        layer.id,
        pointer(['layers', index, 'id']),
        'EVT_DUPLICATE_LAYER_ID',
        'layer id',
      )
    })

    const groupIds = new Set<string>()
    ;(event.groups ?? []).forEach((group, index) => {
      duplicate(
        diagnostics,
        groupIds,
        group.id,
        pointer(['groups', index, 'id']),
        'EVT_DUPLICATE_GROUP_ID',
        'group id',
      )
    })

    const fxIds = new Set<string>()
    ;(event.fx ?? []).forEach((fx, index) => {
      const at = pointer(['fx', index, 'id'])
      duplicate(diagnostics, fxIds, fx.id, at, 'EVT_DUPLICATE_FX_ID', 'FX id')
    })
    ;(event.groups ?? []).forEach((group, groupIndex) => {
      ;(group.fx ?? []).forEach((fx, fxIndex) => {
        const at = pointer(['groups', groupIndex, 'fx', fxIndex, 'id'])
        duplicate(diagnostics, fxIds, fx.id, at, 'EVT_DUPLICATE_FX_ID', 'FX id')
      })
    })

    const itemIds = new Set<string>()
    event.layers.forEach((layer, layerIndex) => {
      ;(layer.playlist?.items ?? []).forEach((item, itemIndex) => {
        duplicate(
          diagnostics,
          itemIds,
          item.id,
          pointer(['layers', layerIndex, 'playlist', 'items', itemIndex, 'id']),
          'EVT_DUPLICATE_ITEM_ID',
          'playlist item id',
        )
      })
      ;(layer.scatter?.items ?? []).forEach((item, itemIndex) => {
        duplicate(
          diagnostics,
          itemIds,
          item.id,
          pointer(['layers', layerIndex, 'scatter', 'items', itemIndex, 'id']),
          'EVT_DUPLICATE_ITEM_ID',
          'scatter item id',
        )
      })
    })

    const segmentIds = new Set<string>()
    ;(event.segments ?? []).forEach((segment, index) => {
      duplicate(
        diagnostics,
        segmentIds,
        segment.id,
        pointer(['segments', index, 'id']),
        'SEG_DUPLICATE_ID',
        'segment id',
      )
    })

    const parameterIds = new Set<string>()
    const parameterNames = new Set<string>()
    ;(event.parameters ?? []).forEach((parameter, index) => {
      const at = parameterPointer(eventIndex, index)
      duplicate(
        diagnostics,
        parameterIds,
        parameter.id,
        `${at}/id`,
        'PAR_DUPLICATE_ID',
        'parameter id',
      )
      if (parameterNames.has(parameter.name)) {
        diagnostics.push(
          error(
            'PAR_DUPLICATE_NAME',
            `${at}/name`,
            `Duplicate parameter name "${parameter.name}".`,
            'Event parameter names must be unique (spec.md PAR-3).',
          ),
        )
      }
      parameterNames.add(parameter.name)
    })
  })

  const bankParameterIds = new Set<string>()
  const bankParameterNames = new Set<string>()
  ;(bank.parameters ?? []).forEach((parameter, index) => {
    const at = bankParameterPointer(index)
    duplicate(
      diagnostics,
      bankParameterIds,
      parameter.id,
      `${at}/id`,
      'PAR_DUPLICATE_ID',
      'parameter id',
    )
    if (bankParameterNames.has(parameter.name)) {
      diagnostics.push(
        error(
          'PAR_DUPLICATE_NAME',
          `${at}/name`,
          `Duplicate parameter name "${parameter.name}".`,
          'Bank parameter names must be unique (spec.md PAR-3).',
        ),
      )
    }
    bankParameterNames.add(parameter.name)
  })

  return diagnostics
}

const targetKey = (target: ParameterTarget): string => {
  const binding = target.property ?? target.providerParam ?? ''
  switch (target.scope) {
    case 'bank':
      return `bank::${binding}`
    case 'event':
      return `event::${binding}`
    case 'layer':
      return `layer:${target.layerId ?? ''}:${binding}`
    case 'group':
      return `group:${target.groupId ?? ''}:${binding}`
    case 'fx':
      return `fx:${target.groupId ?? ''}/${target.fxId ?? ''}:${binding}`
  }
}

/** Parameter ranges, defaults and duplicate target bindings (PAR-7, PAR-8). */
export function validateParameters(bank: Bank): Diagnostic[] {
  const diagnostics: Diagnostic[] = []

  const check = (parameter: Parameter, pointer: string): void => {
    if (parameter.min >= parameter.max) {
      diagnostics.push(
        error(
          'PAR_RANGE',
          pointer,
          `Parameter "${parameter.name}" has min ${parameter.min} >= max ${parameter.max}.`,
        ),
      )
    }
    if (parameter.defaultValue < parameter.min || parameter.defaultValue > parameter.max) {
      diagnostics.push(
        error(
          'PAR_DEFAULT_RANGE',
          pointer,
          `Parameter "${parameter.name}" defaults to ${parameter.defaultValue}, outside [${parameter.min}, ${parameter.max}].`,
        ),
      )
    }
    if (parameter.target?.providerParam !== undefined && (parameter.min < 0 || parameter.max > 1)) {
      diagnostics.push(
        error(
          'PAR_RANGE',
          pointer,
          `Parameter "${parameter.name}" targets a provider parameter and must stay inside 0..1.`,
          'Provider parameters are normalized 0–1 (spec.md PAR-16).',
        ),
      )
    }
  }

  ;(bank.parameters ?? []).forEach((parameter, index) =>
    check(parameter, bankParameterPointer(index)),
  )

  bank.events.forEach((event, eventIndex) => {
    ;(event.parameters ?? []).forEach((parameter, index) =>
      check(parameter, parameterPointer(eventIndex, index)),
    )

    // Event parameters shadow bank parameters of the same name (PAR-3).
    const effective = new Map<string, { parameter: Parameter; pointer: string }>()

    ;(bank.parameters ?? []).forEach((parameter, index) => {
      if (parameter.target?.scope === 'bank') {
        effective.set(parameter.name, { parameter, pointer: bankParameterPointer(index) })
      }
    })
    ;(event.parameters ?? []).forEach((parameter, index) => {
      effective.set(parameter.name, { parameter, pointer: parameterPointer(eventIndex, index) })
    })

    const byTarget = new Map<string, string>()
    for (const [name, { parameter, pointer }] of effective) {
      if (parameter.target === undefined) continue

      const key = targetKey(parameter.target)
      const previous = byTarget.get(key)

      if (previous !== undefined) {
        diagnostics.push(
          error(
            'PAR_DUPLICATE_TARGET',
            pointer,
            `Parameters "${previous}" and "${name}" drive the same ${key}.`,
            'At most one parameter may target a property (spec.md PAR-7).',
          ),
        )
      } else {
        byTarget.set(key, name)
      }
    }
  })

  return diagnostics
}

/** Segment geometry, ordering and start segment (SEG-1…SEG-7). */
export function validateSegments(bank: Bank): Diagnostic[] {
  const diagnostics: Diagnostic[] = []

  bank.events.forEach((event, eventIndex) => {
    if (event.type !== 'timeline') return

    const segments = event.segments ?? []
    const pointer = (tail: ReadonlyArray<string | number>): string =>
      toJsonPointer(['events', eventIndex, ...tail])

    if (!segments.some((segment) => segment.id === event.startSegmentId)) {
      diagnostics.push(
        error(
          'SEG_UNKNOWN_START',
          pointer(['startSegmentId']),
          `startSegmentId "${event.startSegmentId ?? ''}" does not name a segment.`,
          'Point it at one of the event segments (spec.md EVT-3).',
        ),
      )
    }

    let previous: Segment | undefined
    segments.forEach((segment, index) => {
      const at = pointer(['segments', index])

      if (segment.start >= segment.end) {
        diagnostics.push(
          error(
            'SEG_EMPTY',
            `${at}/start`,
            `Segment "${segment.id}" has start ${segment.start} >= end ${segment.end}.`,
          ),
        )
      }

      if (event.duration !== undefined && segment.end > event.duration) {
        diagnostics.push(
          error(
            'SEG_OUT_OF_RANGE',
            `${at}/end`,
            `Segment "${segment.id}" ends at ${segment.end}, after the event duration ${event.duration}.`,
          ),
        )
      }

      if (previous !== undefined) {
        if (segment.start < previous.start) {
          diagnostics.push(
            error(
              'SEG_UNORDERED',
              `${at}/start`,
              `Segment "${segment.id}" starts before "${previous.id}"; segments must be in ascending order.`,
            ),
          )
        } else if (segment.start < previous.end) {
          diagnostics.push(
            error(
              'SEG_OVERLAP',
              `${at}/start`,
              `Segments "${previous.id}" and "${segment.id}" overlap.`,
              'Segments partition the timeline and must not overlap (spec.md SEG-2).',
            ),
          )
        }
      }

      previous = segment
    })
  })

  return diagnostics
}

/** Envelope point ordering and domain ranges (ENV-1…ENV-3). */
export function validateEnvelopes(bank: Bank): Diagnostic[] {
  const diagnostics: Diagnostic[] = []

  const check = (parameter: Parameter, pointer: string): void => {
    const envelope: Envelope | undefined = parameter.envelope
    if (envelope === undefined) return

    const domain = envelope.domain ?? 'timeline_normalized'

    envelope.points.forEach((point, index) => {
      const at = `${pointer}/envelope/points/${index}/x`
      const previous = envelope.points[index - 1]

      if (previous !== undefined && point.x <= previous.x) {
        diagnostics.push(
          error(
            'ENV_NOT_MONOTONIC',
            at,
            `Envelope points must increase strictly; ${point.x} follows ${previous.x}.`,
          ),
        )
      }

      if (domain === 'timeline_normalized' && (point.x < 0 || point.x > 1)) {
        diagnostics.push(
          error('ENV_X_RANGE', at, `Normalised envelope x=${point.x} is outside [0, 1].`),
        )
      }

      if (domain === 'timeline_seconds' && point.x < 0) {
        diagnostics.push(
          error('ENV_X_RANGE', at, `Timeline envelope x=${point.x} must not be negative.`),
        )
      }
    })
  }

  ;(bank.parameters ?? []).forEach((parameter, index) =>
    check(parameter, bankParameterPointer(index)),
  )

  bank.events.forEach((event, eventIndex) => {
    ;(event.parameters ?? []).forEach((parameter, index) =>
      check(parameter, parameterPointer(eventIndex, index)),
    )
  })

  return diagnostics
}

const fxChain = (event: Event, groupId: string): Event['fx'] | undefined => {
  if (groupId === 'master') return event.fx
  return event.groups?.find((group) => group.id === groupId)?.fx
}

/** Owner and property references for every parameter target (PROP-2, FX-5). */
export function validateReferences(bank: Bank): Diagnostic[] {
  const diagnostics: Diagnostic[] = []
  const vocabulary = loadProperties()

  bank.events.forEach((event, eventIndex) => {
    const pointer = (tail: ReadonlyArray<string | number>): string =>
      toJsonPointer(['events', eventIndex, ...tail])

    const layers = new Map(event.layers.map((layer) => [layer.id, layer]))
    const groups = new Map((event.groups ?? []).map((group) => [group.id, group]))

    event.layers.forEach((layer, index) => {
      if (layer.groupId !== undefined && !groups.has(layer.groupId)) {
        diagnostics.push(
          error(
            'LAY_UNKNOWN_GROUP',
            pointer(['layers', index, 'groupId']),
            `Layer "${layer.id}" routes to unknown group "${layer.groupId}".`,
          ),
        )
      }

      const playlist = layer.playlist
      if (playlist === undefined) return
      const groupNames = new Set(
        playlist.items
          .map((item) => item.group)
          .filter((group): group is string => group !== undefined),
      )
      if (groupNames.size > 0 && playlist.selector === undefined) {
        diagnostics.push(
          error(
            'PLA_GROUP_NO_SELECTOR',
            pointer(['layers', index, 'playlist']),
            `Layer "${layer.id}" labels variations with groups but has no selector.`,
            'Add playlist.selector naming the trigger argument that picks a group (spec.md PLA-8).',
          ),
        )
      }
      if (playlist.defaultGroup !== undefined && !groupNames.has(playlist.defaultGroup)) {
        diagnostics.push(
          error(
            'PLA_UNKNOWN_DEFAULT_GROUP',
            pointer(['layers', index, 'playlist', 'defaultGroup']),
            `Default group "${playlist.defaultGroup}" matches no variation group in layer "${layer.id}".`,
            'Use one of the group labels present on the playlist items (spec.md PLA-9).',
          ),
        )
      }
    })

    ;(event.parameters ?? []).forEach((parameter, index) => {
      const target = parameter.target
      if (target === undefined) return

      const at = `${parameterPointer(eventIndex, index)}/target`

      // Provider-owned parameters resolve through the provider registry at load
      // time (PRV-2, PRV-3); the core validator can only check the layer owner.
      if (target.providerParam !== undefined) {
        if (
          target.scope === 'layer' &&
          (target.layerId === undefined || !layers.has(target.layerId))
        ) {
          diagnostics.push(
            error('PAR_UNKNOWN_LAYER', `${at}/layerId`, `Unknown layer "${target.layerId ?? ''}".`),
          )
        }
        return
      }

      const propertyName = target.property
      if (propertyName === undefined) return
      const property = propertyFor(target.scope, propertyName)

      if (property === undefined) {
        diagnostics.push(
          error(
            'PAR_UNKNOWN_PROPERTY',
            `${at}/property`,
            `Property "${propertyName}" is not valid for scope "${target.scope}".`,
            'See the property vocabulary in spec.md §6.7.',
          ),
        )
        return
      }

      switch (target.scope) {
        case 'layer': {
          if (target.layerId === undefined || !layers.has(target.layerId)) {
            diagnostics.push(
              error(
                'PAR_UNKNOWN_LAYER',
                `${at}/layerId`,
                `Unknown layer "${target.layerId ?? ''}".`,
              ),
            )
          }
          return
        }
        case 'group': {
          if (target.groupId === undefined || !groups.has(target.groupId)) {
            diagnostics.push(
              error(
                'PAR_UNKNOWN_GROUP',
                `${at}/groupId`,
                `Unknown group "${target.groupId ?? ''}".`,
              ),
            )
          }
          return
        }
        case 'fx': {
          const chain = fxChain(event, target.groupId ?? '')
          if (chain === undefined) {
            diagnostics.push(
              error(
                'PAR_UNKNOWN_GROUP',
                `${at}/groupId`,
                `Unknown FX group "${target.groupId ?? ''}".`,
              ),
            )
            return
          }

          const processor = chain.find((fx) => fx.id === target.fxId)
          if (processor === undefined) {
            diagnostics.push(
              error('PAR_UNKNOWN_FX', `${at}/fxId`, `Unknown FX processor "${target.fxId ?? ''}".`),
            )
            return
          }

          const allowed = vocabulary.fxTypes[processor.type]?.params ?? []
          if (!allowed.includes(propertyName)) {
            diagnostics.push(
              error(
                'FX_UNKNOWN_PARAM',
                `${at}/property`,
                `Processor type "${processor.type}" has no parameter "${propertyName}".`,
              ),
            )
          }
          return
        }
        default:
          return
      }
    })
  })

  ;(bank.parameters ?? []).forEach((parameter, index) => {
    const target = parameter.target
    if (target === undefined || target.scope !== 'bank') return

    if (target.property === undefined || propertyFor('bank', target.property) === undefined) {
      diagnostics.push(
        error(
          'PAR_UNKNOWN_PROPERTY',
          `${bankParameterPointer(index)}/target/property`,
          `Property "${target.property ?? ''}" is not valid for scope "bank".`,
        ),
      )
    }
  })

  return diagnostics
}

export function validateSemantics(bank: Bank): Diagnostic[] {
  return [
    ...validateIds(bank),
    ...validateParameters(bank),
    ...validateSegments(bank),
    ...validateEnvelopes(bank),
    ...validateReferences(bank),
  ]
}
