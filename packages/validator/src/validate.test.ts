import { fileURLToPath } from 'node:url'

import { describe, expect, it } from 'vitest'

import { validate } from './index.js'

const bundle = (name: string): string =>
  fileURLToPath(new URL(`../test/bundles/${name}`, import.meta.url))

const conformanceFixture = (name: string): string =>
  fileURLToPath(new URL(`../../../conformance/fixtures/${name}`, import.meta.url))

describe('validate', () => {
  it('accepts a structurally valid bundle', () => {
    const result = validate(bundle('valid'))

    expect(result.diagnostics).toEqual([])
    expect(result.ok).toBe(true)
  })

  it('reports missing required properties', () => {
    const result = validate(bundle('missing-layers'))

    expect(result.ok).toBe(false)
    expect(result.diagnostics.map((diagnostic) => diagnostic.code)).toContain('SCHEMA_REQUIRED')
    expect(result.diagnostics[0]?.message).toMatch(/layers/)
  })

  it('reports unknown properties in strict mode', () => {
    const result = validate(bundle('unknown-property'))

    expect(result.ok).toBe(false)
    expect(result.diagnostics.map((diagnostic) => diagnostic.code)).toContain(
      'SCHEMA_UNKNOWN_PROPERTY',
    )
    expect(result.diagnostics[0]?.hint).toMatch(/extensions/)
  })

  it('ignores unknown properties in lenient mode', () => {
    const result = validate(bundle('unknown-property'), { lenient: true })

    expect(result.ok).toBe(true)
    expect(result.diagnostics).toEqual([])
  })

  it('reports malformed JSON', () => {
    const result = validate(bundle('broken-json'))

    expect(result.ok).toBe(false)
    expect(result.diagnostics[0]?.code).toBe('BUNDLE_INVALID_JSON')
  })

  it('fails a fixture with duplicate parameter targets (AC-28)', () => {
    const result = validate(conformanceFixture('duplicate-target'))

    expect(result.ok).toBe(false)
    expect(result.diagnostics.map((diagnostic) => diagnostic.code)).toContain(
      'PAR_DUPLICATE_TARGET',
    )
  })

  it('rejects audio paths that escape the bundle (AC-4)', () => {
    const result = validate(bundle('path-escape'))

    expect(result.ok).toBe(false)
    expect(result.diagnostics.map((diagnostic) => diagnostic.code)).toContain('BANK_PATH_ESCAPE')
    expect(result.diagnostics[0]?.pointer).toBe('/events/0/layers/0/audio')
  })

  it('reports a missing bundle', () => {
    const result = validate(bundle('does-not-exist'))

    expect(result.ok).toBe(false)
    expect(result.diagnostics[0]?.code).toBe('BUNDLE_NOT_FOUND')
  })
})
