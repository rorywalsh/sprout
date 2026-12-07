import { readFileSync, readdirSync } from 'node:fs'
import { join } from 'node:path'
import { fileURLToPath } from 'node:url'

import { describe, expect, it } from 'vitest'

import { createCapabilitiesValidator, createProviderValidator } from './schema.js'

const providerExamples = fileURLToPath(
  new URL('../../../schema/examples/providers/', import.meta.url),
)
const capabilityExamples = fileURLToPath(
  new URL('../../../schema/examples/capabilities/', import.meta.url),
)

const readJson = (path: string): unknown => JSON.parse(readFileSync(path, 'utf8'))

const providerFiles = readdirSync(providerExamples, { recursive: true })
  .map((name) => String(name))
  .filter((name) => name.endsWith('provider.json'))
  .sort()
const capabilityFiles = readdirSync(capabilityExamples)
  .filter((name) => name.endsWith('.json'))
  .sort()

const validProvider = (): Record<string, unknown> =>
  readJson(join(providerExamples, 'acme-tape', 'provider.json')) as Record<string, unknown>

const validCapabilities = (): Record<string, unknown> =>
  readJson(join(capabilityExamples, 'preview-registry.json')) as Record<string, unknown>

describe('provider.schema.json', () => {
  it('compiles under strict draft 2020-12', () => {
    expect(() => createProviderValidator()).not.toThrow()
  })

  it('ships provider examples', () => {
    expect(providerFiles.length).toBeGreaterThan(0)
  })

  it.each(providerFiles)('validates %s', (name) => {
    const validate = createProviderValidator()
    const ok = validate(readJson(join(providerExamples, name)))
    expect(validate.errors ?? []).toEqual([])
    expect(ok).toBe(true)
  })

  it('rejects a binary with no content hash', () => {
    const validate = createProviderValidator()
    const provider = structuredClone(validProvider())
    const binaries = provider.binaries as Array<Record<string, unknown>>
    delete binaries[0]!.hash

    expect(validate(provider)).toBe(false)
  })

  it('rejects a non-sha256 content hash', () => {
    const validate = createProviderValidator()
    const provider = structuredClone(validProvider())
    const binaries = provider.binaries as Array<Record<string, unknown>>
    binaries[0]!.hash = 'deadbeef'

    expect(validate(provider)).toBe(false)
  })

  it('rejects a source provider with input channels', () => {
    const validate = createProviderValidator()
    const provider = structuredClone(validProvider())
    provider.kind = 'source'
    provider.channels = { in: 2, out: 2 }

    expect(validate(provider)).toBe(false)
  })

  it('rejects an absolute or traversing binary path', () => {
    const validate = createProviderValidator()
    const provider = structuredClone(validProvider())
    const binaries = provider.binaries as Array<Record<string, unknown>>
    binaries[0]!.path = '../acme_tape.dll'

    expect(validate(provider)).toBe(false)
  })

  it('rejects a provider without an ABI version', () => {
    const validate = createProviderValidator()
    const provider = structuredClone(validProvider())
    delete provider.abiVersion

    expect(validate(provider)).toBe(false)
  })
})

describe('capabilities.schema.json', () => {
  it('compiles under strict draft 2020-12', () => {
    expect(() => createCapabilitiesValidator()).not.toThrow()
  })

  it('ships capability examples', () => {
    expect(capabilityFiles.length).toBeGreaterThan(0)
  })

  it.each(capabilityFiles)('validates %s', (name) => {
    const validate = createCapabilitiesValidator()
    const ok = validate(readJson(join(capabilityExamples, name)))
    expect(validate.errors ?? []).toEqual([])
    expect(ok).toBe(true)
  })

  it('accepts a zero-FX, zero-provider runtime', () => {
    const validate = createCapabilitiesValidator()
    expect(validate(readJson(join(capabilityExamples, 'zero-fx-runtime.json')))).toBe(true)
  })

  it('rejects a provider reference without a hash', () => {
    const validate = createCapabilitiesValidator()
    const capabilities = structuredClone(validCapabilities())
    const providers = capabilities.providers as Array<Record<string, unknown>>
    delete providers[0]!.hash

    expect(validate(capabilities)).toBe(false)
  })

  it('rejects an unknown codec or standard FX type', () => {
    const validate = createCapabilitiesValidator()
    const badCodec = structuredClone(validCapabilities())
    badCodec.codecs = ['wav', 'aiff']
    expect(validate(badCodec)).toBe(false)

    const badFx = structuredClone(validCapabilities())
    badFx.standardFx = ['reverb']
    expect(validate(badFx)).toBe(false)
  })

  it('rejects duplicate provider references', () => {
    const validate = createCapabilitiesValidator()
    const capabilities = structuredClone(validCapabilities())
    const providers = capabilities.providers as Array<Record<string, unknown>>
    providers.push(structuredClone(providers[0]!))

    expect(validate(capabilities)).toBe(false)
  })
})
