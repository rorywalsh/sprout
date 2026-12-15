import { describe, expect, it } from 'vitest'

import type { Bank, Diagnostic, Event, Parameter, Segment } from '@sprout/core'

import { validateSemantics } from './semantic.js'
import { validateWarnings } from './warnings.js'

const segment = (overrides: Partial<Segment> = {}): Segment => ({
  id: 'seg_a',
  name: 'A',
  start: 0,
  end: 8,
  ...overrides,
})

const timeline = (overrides: Partial<Event> = {}): Event => ({
  id: 'evt_a',
  name: 'A',
  type: 'timeline',
  duration: 8,
  startSegmentId: 'seg_a',
  segments: [segment()],
  layers: [{ id: 'lyr_a', audio: 'audio/a.wav' }],
  ...overrides,
})

const parameter = (overrides: Partial<Parameter> = {}): Parameter => ({
  id: 'param_x',
  name: 'x',
  defaultValue: 0,
  min: 0,
  max: 1,
  ...overrides,
})

const bank = (events: Event[], parameters: Parameter[] = []): Bank => ({
  schemaVersion: '2.1.0',
  bankId: 'bank_test',
  name: 'Test',
  events,
  ...(parameters.length > 0 ? { parameters } : {}),
})

const codes = (diagnostics: readonly Diagnostic[]): string[] =>
  diagnostics.map((diagnostic) => diagnostic.code)

const all = (value: Bank): Diagnostic[] => [...validateSemantics(value), ...validateWarnings(value)]

describe('identity', () => {
  it('reports duplicate event ids', () => {
    expect(codes(validateSemantics(bank([timeline(), timeline({ name: 'B' })])))).toContain(
      'BANK_DUPLICATE_EVENT_ID',
    )
  })

  it('reports duplicate layer ids', () => {
    const value = bank([
      timeline({
        layers: [
          { id: 'lyr_a', audio: 'audio/a.wav' },
          { id: 'lyr_a', audio: 'audio/b.wav' },
        ],
      }),
    ])

    expect(codes(validateSemantics(value))).toContain('EVT_DUPLICATE_LAYER_ID')
  })

  it('reports duplicate parameter names', () => {
    const value = bank([
      timeline({
        parameters: [parameter({ id: 'p1' }), parameter({ id: 'p2' })],
      }),
    ])

    expect(codes(validateSemantics(value))).toContain('PAR_DUPLICATE_NAME')
  })

  it('allows an event parameter to shadow a bank parameter name', () => {
    const value = bank(
      [timeline({ parameters: [parameter({ name: 'shared' })] })],
      [
        parameter({
          id: 'bank_p',
          name: 'shared',
          target: { scope: 'bank', property: 'reverbSend' },
        }),
      ],
    )

    expect(codes(validateSemantics(value))).not.toContain('PAR_DUPLICATE_NAME')
  })
})

describe('parameters', () => {
  it('reports a default outside min/max', () => {
    const value = bank([timeline({ parameters: [parameter({ defaultValue: 2 })] })])

    expect(codes(validateSemantics(value))).toContain('PAR_DEFAULT_RANGE')
  })

  it('reports two parameters driving the same property', () => {
    const target = { scope: 'layer' as const, layerId: 'lyr_a', property: 'gainDb' as const }
    const value = bank([
      timeline({
        parameters: [
          parameter({ id: 'p1', name: 'a', min: -96, max: 24, target }),
          parameter({ id: 'p2', name: 'b', min: -96, max: 24, target }),
        ],
      }),
    ])

    expect(codes(validateSemantics(value))).toContain('PAR_DUPLICATE_TARGET')
  })

  it('reports provider parameter ranges outside 0..1', () => {
    const target = { scope: 'layer' as const, layerId: 'lyr_a', providerParam: 'pitch' }
    const value = bank([
      timeline({
        parameters: [parameter({ min: -1, max: 2, target })],
      }),
    ])

    expect(codes(validateSemantics(value))).toContain('PAR_RANGE')
  })
})

describe('segments', () => {
  it('reports a start segment that does not exist', () => {
    const value = bank([timeline({ startSegmentId: 'nope' })])

    expect(codes(validateSemantics(value))).toContain('SEG_UNKNOWN_START')
  })

  it('reports overlapping segments', () => {
    const value = bank([
      timeline({
        segments: [segment({ id: 'a', start: 0, end: 6 }), segment({ id: 'b', start: 4, end: 8 })],
      }),
    ])

    expect(codes(validateSemantics(value))).toContain('SEG_OVERLAP')
  })

  it('reports a segment past the event duration', () => {
    const value = bank([timeline({ segments: [segment({ end: 9 })] })])

    expect(codes(validateSemantics(value))).toContain('SEG_OUT_OF_RANGE')
  })

  it('reports out-of-order segments', () => {
    const value = bank([
      timeline({
        segments: [segment({ id: 'b', start: 4, end: 8 }), segment({ id: 'a', start: 0, end: 4 })],
      }),
    ])

    expect(codes(validateSemantics(value))).toContain('SEG_UNORDERED')
  })
})

describe('envelopes', () => {
  it('reports non-monotonic points', () => {
    const value = bank([
      timeline({
        parameters: [
          parameter({
            envelope: {
              enabled: true,
              domain: 'timeline_normalized',
              points: [
                { x: 0.5, value: 1 },
                { x: 0.2, value: 2 },
              ],
            },
          }),
        ],
      }),
    ])

    expect(codes(validateSemantics(value))).toContain('ENV_NOT_MONOTONIC')
  })

  it('reports timeline_normalized x outside 0..1', () => {
    const value = bank([
      timeline({
        parameters: [
          parameter({
            envelope: {
              enabled: true,
              domain: 'timeline_normalized',
              points: [{ x: 0 }, { x: 2, value: 1 }],
            },
          }),
        ],
      }),
    ])

    expect(codes(validateSemantics(value))).toContain('ENV_X_RANGE')
  })
})

describe('references', () => {
  it('reports an unknown layer target', () => {
    const value = bank([
      timeline({
        parameters: [
          parameter({ target: { scope: 'layer', layerId: 'nope', property: 'gainDb' } }),
        ],
      }),
    ])

    expect(codes(validateSemantics(value))).toContain('PAR_UNKNOWN_LAYER')
  })

  it('reports grouped playlist items without a selector', () => {
    const value = bank([
      timeline({
        layers: [
          {
            id: 'lyr_a',
            playlist: {
              mode: 'shuffle',
              items: [
                { id: 'a', audio: 'audio/a.wav', group: 'gravel' },
                { id: 'b', audio: 'audio/b.wav', group: 'concrete' },
              ],
            },
          },
        ],
      }),
    ])

    expect(codes(validateSemantics(value))).toContain('PLA_GROUP_NO_SELECTOR')
  })

  it('reports a default group that matches no item group', () => {
    const value = bank([
      timeline({
        layers: [
          {
            id: 'lyr_a',
            playlist: {
              mode: 'shuffle',
              selector: 'surface',
              defaultGroup: 'wood',
              items: [{ id: 'a', audio: 'audio/a.wav', group: 'gravel' }],
            },
          },
        ],
      }),
    ])

    expect(codes(validateSemantics(value))).toContain('PLA_UNKNOWN_DEFAULT_GROUP')
  })

  it('accepts named variation groups with a selector and default group', () => {
    const value = bank([
      timeline({
        layers: [
          {
            id: 'lyr_a',
            playlist: {
              mode: 'shuffle',
              selector: 'surface',
              defaultGroup: 'gravel',
              items: [
                { id: 'a', audio: 'audio/a.wav', group: 'gravel' },
                { id: 'b', audio: 'audio/b.wav', group: 'concrete' },
                { id: 'c', audio: 'audio/c.wav', group: 'wood' },
              ],
            },
          },
        ],
      }),
    ])

    expect(validateSemantics(value)).toEqual([])
  })

  it('reports a layer routed to an unknown group', () => {
    const value = bank([
      timeline({ layers: [{ id: 'lyr_a', audio: 'audio/a.wav', groupId: 'nope' }] }),
    ])

    expect(codes(validateSemantics(value))).toContain('LAY_UNKNOWN_GROUP')
  })

  it('reports a property that is illegal for its scope', () => {
    const value = bank([
      timeline({
        parameters: [parameter({ target: { scope: 'event', property: 'cutoffHz' } })],
      }),
    ])

    expect(codes(validateSemantics(value))).toContain('PAR_UNKNOWN_PROPERTY')
  })

  it('reports an FX property the processor type does not have', () => {
    const value = bank([
      timeline({
        groups: [
          {
            id: 'grp',
            name: 'Group',
            fx: [
              {
                id: 'fx_comp',
                type: 'compressor',
                params: { thresholdDb: -18, ratio: 3 },
              },
            ],
          },
        ],
        layers: [{ id: 'lyr_a', audio: 'audio/a.wav', groupId: 'grp' }],
        parameters: [
          parameter({
            target: { scope: 'fx', groupId: 'grp', fxId: 'fx_comp', property: 'cutoffHz' },
          }),
        ],
      }),
    ])

    expect(codes(validateSemantics(value))).toContain('FX_UNKNOWN_PARAM')
  })
})

describe('warnings', () => {
  it('warns about a parameter with no target', () => {
    const value = bank([timeline({ parameters: [parameter()] })])

    expect(codes(validateWarnings(value))).toContain('PAR_NO_TARGET')
  })

  it('warns about an unused group', () => {
    const value = bank([timeline({ groups: [{ id: 'grp', name: 'Group' }] })])

    expect(codes(validateWarnings(value))).toContain('GRP_UNUSED')
  })

  it('warns about spawnRate on a non-scatter layer', () => {
    const value = bank([
      timeline({
        parameters: [
          parameter({ target: { scope: 'layer', layerId: 'lyr_a', property: 'spawnRate' } }),
        ],
      }),
    ])

    expect(codes(validateWarnings(value))).toContain('PAR_SPAWN_RATE_NOT_SCATTER')
  })

  it('warns about exp interpolation across a non-positive value', () => {
    const value = bank([
      timeline({
        parameters: [
          parameter({
            envelope: {
              enabled: true,
              domain: 'timeline_seconds',
              points: [
                { x: 0, value: 0, curve: 'exp' },
                { x: 1, value: 10 },
              ],
            },
          }),
        ],
      }),
    ])

    expect(codes(validateWarnings(value))).toContain('ENV_EXP_NONPOSITIVE')
  })
})

describe('clean bank', () => {
  it('produces no diagnostics', () => {
    const value = bank([timeline()])

    expect(all(value)).toEqual([])
  })
})
