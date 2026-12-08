import { readFileSync, readdirSync } from 'node:fs'
import { join } from 'node:path'
import { fileURLToPath } from 'node:url'

import { describe, expect, it } from 'vitest'

import { createBankValidator, loadBankSchema } from './schema.js'

const readJson = (relativePath: string): unknown =>
  JSON.parse(readFileSync(fileURLToPath(new URL(relativePath, import.meta.url)), 'utf8'))

const schema = loadBankSchema() as Record<string, unknown>

const createValidator = () => createBankValidator(schema)

const actionBank = {
  schemaVersion: '2.0.0',
  bankId: 'bank_min',
  name: 'Minimal bank',
  events: [
    {
      id: 'evt_footstep',
      name: 'Footstep',
      type: 'action',
      maxVoices: 4,
      layers: [
        {
          id: 'lyr_heel',
          playlist: {
            mode: 'shuffle',
            items: [{ id: 'var_heel_1', audio: 'audio/heel_1.wav' }],
          },
        },
      ],
    },
  ],
}

const timelineBank = {
  schemaVersion: '2.0.0',
  bankId: 'bank_timeline',
  name: 'Timeline bank',
  parameters: [{ id: 'param_throttle', name: 'throttle', defaultValue: 0, min: 0, max: 1 }],
  events: [
    {
      id: 'evt_engine',
      name: 'Engine',
      type: 'timeline',
      duration: 12,
      startSegmentId: 'seg_idle',
      maxVoices: 2,
      segments: [
        { id: 'seg_idle', name: 'Idle', start: 0, end: 4, loop: false },
        { id: 'seg_cruise', name: 'Cruise', start: 4, end: 8, loop: true },
      ],
      groups: [
        {
          id: 'grp_body',
          name: 'Engine body',
          gainDb: -3,
          fx: [{ id: 'fx_lpf', type: 'lowpass', params: { cutoffHz: 1200, q: 0.7 } }],
        },
      ],
      layers: [
        {
          id: 'lyr_core',
          audio: 'audio/core.wav',
          startTime: 0,
          duration: 12,
          groupId: 'grp_body',
        },
        {
          id: 'lyr_rain',
          startTime: 5,
          duration: 3,
          scatter: {
            items: [{ id: 'var_rain_1', audio: 'audio/rain_1.ogg' }],
            spawnRate: 6,
            maxConcurrent: 4,
            panSpread: 0.6,
          },
        },
      ],
      parameters: [
        {
          id: 'param_cutoff',
          name: 'cutoff',
          defaultValue: 1200,
          min: 120,
          max: 16000,
          target: { scope: 'fx', groupId: 'grp_body', fxId: 'fx_lpf', property: 'cutoffHz' },
        },
        {
          id: 'param_rain',
          name: 'rain',
          defaultValue: 0.5,
          min: 0,
          max: 1,
          target: { scope: 'layer', layerId: 'lyr_rain', property: 'spawnRate' },
          envelope: {
            enabled: true,
            domain: 'timeline_seconds',
            points: [
              { x: 0, value: 0 },
              { x: 1, value: 12, curve: 'smooth' },
            ],
          },
        },
      ],
    },
  ],
}

describe('audio-bank.schema.json', () => {
  it('compiles under strict draft 2020-12', () => {
    expect(() => createBankValidator()).not.toThrow()
  })

  it('accepts a minimal action bank', () => {
    const validate = createValidator()
    const ok = validate(actionBank)
    expect(validate.errors ?? []).toEqual([])
    expect(ok).toBe(true)
  })

  it('accepts a timeline bank with groups, FX, scatter and parameter targets', () => {
    const validate = createValidator()
    const ok = validate(timelineBank)
    expect(validate.errors ?? []).toEqual([])
    expect(ok).toBe(true)
  })

  it('accepts a provider parameter target and an action generator layer', () => {
    const validate = createValidator()
    const bank = {
      schemaVersion: '2.0.0',
      bankId: 'bank_provider',
      name: 'Provider bank',
      events: [
        {
          id: 'evt_donkey',
          name: 'Donkey',
          type: 'action',
          layers: [
            {
              id: 'lyr_donkey',
              generator: { provider: 'cats.donkey', params: { pitch: 0.5 } },
            },
          ],
          extensions: {
            cats: {
              fx: [{ id: 'fx_tape', provider: 'cats.tape', params: { drive: 0.4 } }],
            },
          },
          parameters: [
            {
              id: 'par_pitch',
              name: 'pitch',
              defaultValue: 0.5,
              min: 0,
              max: 1,
              target: { scope: 'layer', layerId: 'lyr_donkey', providerParam: 'pitch' },
            },
            {
              id: 'par_drive',
              name: 'drive',
              defaultValue: 0.4,
              min: 0,
              max: 1,
              target: { scope: 'fx', groupId: 'master', fxId: 'fx_tape', providerParam: 'drive' },
            },
          ],
        },
      ],
    }

    const ok = validate(bank)
    expect(validate.errors ?? []).toEqual([])
    expect(ok).toBe(true)
  })

  it('rejects parameter-domain envelopes and property/providerParam together', () => {
    const validate = createValidator()
    const bank = {
      schemaVersion: '2.0.0',
      bankId: 'bank_bad_parameter',
      name: 'Bad parameter bank',
      events: [
        {
          id: 'evt',
          name: 'Event',
          type: 'action',
          layers: [{ id: 'lyr', audio: 'audio/a.wav' }],
          parameters: [
            {
              id: 'p',
              name: 'level',
              defaultValue: 0,
              min: -96,
              max: 24,
              target: {
                scope: 'layer',
                layerId: 'lyr',
                property: 'gainDb',
                providerParam: 'level',
              },
              envelope: {
                enabled: true,
                domain: 'parameter',
                points: [{ x: 0, value: 0 }],
              },
            },
          ],
        },
      ],
    }

    expect(validate(bank)).toBe(false)
    expect(validate.errors?.length ?? 0).toBeGreaterThan(0)
  })

  it('rejects unknown properties (BANK-7)', () => {
    const validate = createValidator()
    expect(validate({ ...actionBank, generatedBy: { tool: 'old' } })).toBe(false)
  })

  it('rejects a layer with both audio and playlist (LAY-2)', () => {
    const validate = createValidator()
    const bank = structuredClone(actionBank)
    Object.assign(bank.events[0]!.layers[0]!, { audio: 'audio/heel.wav' })
    expect(validate(bank)).toBe(false)
  })

  it('rejects an action event that declares segments (EVT-2)', () => {
    const validate = createValidator()
    const bank = structuredClone(actionBank)
    Object.assign(bank.events[0]!, {
      segments: [{ id: 'seg_a', name: 'A', start: 0, end: 1 }],
    })
    expect(validate(bank)).toBe(false)
  })

  it('rejects a layer-scoped target without layerId (PROP-2)', () => {
    const validate = createValidator()
    const bank = structuredClone(timelineBank)
    const parameter = bank.events[0]!.parameters[1]!
    parameter.target = { scope: 'layer', property: 'spawnRate' }
    expect(validate(bank)).toBe(false)
  })

  it('keeps the property vocabulary in sync with schema/properties.json', () => {
    const vocabulary = readJson('../../../schema/properties.json') as {
      scopes: Record<string, { properties: Record<string, unknown> }>
      fxTypes: Record<string, { params: string[]; requiredParams: string[] }>
    }

    const defs = schema.$defs as Record<string, { properties: { property: { enum: string[] } } }>
    const fromSchema = [...defs.ParameterTarget!.properties.property.enum].sort()

    const fromVocabulary = new Set<string>()
    for (const scope of Object.values(vocabulary.scopes)) {
      for (const name of Object.keys(scope.properties)) fromVocabulary.add(name)
    }

    expect([...fromVocabulary].sort()).toEqual(fromSchema)

    const fxPropertyNames = new Set(Object.keys(vocabulary.scopes.fx!.properties))
    for (const [type, definition] of Object.entries(vocabulary.fxTypes)) {
      for (const param of definition.params) {
        expect(fxPropertyNames.has(param), `${type}.${param} is missing from scopes.fx`).toBe(true)
      }
      for (const required of definition.requiredParams) {
        expect(definition.params, `${type} requires a param it does not list`).toContain(required)
      }
    }
  })
})

const examplesDirectory = fileURLToPath(new URL('../../../schema/examples/', import.meta.url))
const exampleFiles = readdirSync(examplesDirectory).filter((name) => name.endsWith('.json'))

describe('schema/examples', () => {
  it('ships at least one example', () => {
    expect(exampleFiles.length).toBeGreaterThan(0)
  })

  it.each(exampleFiles)('validates %s', (name) => {
    const validate = createValidator()
    const bank = JSON.parse(readFileSync(join(examplesDirectory, name), 'utf8'))
    const ok = validate(bank)
    expect(validate.errors ?? []).toEqual([])
    expect(ok).toBe(true)
  })
})
