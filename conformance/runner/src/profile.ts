import { readFileSync } from 'node:fs'
import { basename } from 'node:path'

import type { Bank } from '@sprout/core'

import type { AdapterCapabilities, CapabilityProfile } from './adapter.js'

/** Capabilities a fixture bank requires from a target runtime. */
export interface RequiredCapabilities {
  readonly codecs: readonly string[]
  readonly standardFx: readonly string[]
  readonly providers: readonly string[]
}

export interface ProfileCheck {
  /** False means the adapter is missing a capability the profile requires. */
  readonly ok: boolean
  /** True means this fixture is outside the profile and should be skipped. */
  readonly skipped: boolean
  readonly message: string
}

const isObject = (value: unknown): value is Record<string, unknown> =>
  typeof value === 'object' && value !== null && !Array.isArray(value)

const codecFromPath = (path: string): string | undefined => {
  const extension = path.slice(path.lastIndexOf('.') + 1).toLowerCase()
  if (extension === 'wav' || extension === 'wave') return 'wav'
  if (extension === 'ogg' || extension === 'oga') return 'ogg'
  if (extension === 'opus') return 'opus'
  if (extension === 'flac') return 'flac'
  if (extension === 'mp3') return 'mp3'
  if (extension === 'aif' || extension === 'aiff') return 'aiff'
  return undefined
}

/** Walk the bank once to collect audio codecs, standard FX types and provider ids. */
export function requiredCapabilities(bank: Bank): RequiredCapabilities {
  const codecs = new Set<string>()
  const standardFx = new Set<string>()
  const providers = new Set<string>()

  const walk = (value: unknown): void => {
    if (Array.isArray(value)) {
      for (const entry of value) walk(entry)
      return
    }
    if (!isObject(value)) return

    for (const [key, child] of Object.entries(value)) {
      if (key === 'audio' && typeof child === 'string') {
        const codec = codecFromPath(child)
        if (codec !== undefined) codecs.add(codec)
      } else if (key === 'provider' && typeof child === 'string') {
        providers.add(child)
      } else if (key === 'fx' && Array.isArray(child)) {
        for (const processor of child) {
          if (isObject(processor) && typeof processor.type === 'string') {
            standardFx.add(processor.type)
          }
        }
      }
      walk(child)
    }
  }

  walk(bank)
  return {
    codecs: [...codecs].sort(),
    standardFx: [...standardFx].sort(),
    providers: [...providers].sort(),
  }
}

const strings = (value: unknown, label: string): string[] => {
  if (value === undefined) return []
  if (!Array.isArray(value)) throw new Error(`${label} must be an array.`)
  return value.map((entry) => {
    if (typeof entry !== 'string') throw new Error(`${label} entries must be strings.`)
    return entry
  })
}

/** Load a capability profile (`capabilities.json` shape). */
export function loadProfile(path: string): CapabilityProfile {
  const raw: unknown = JSON.parse(readFileSync(path, 'utf8'))
  if (!isObject(raw)) throw new Error(`Profile ${path} is not an object.`)

  const codecs = strings(raw.codecs, 'codecs')
  if (codecs.length === 0) throw new Error('A profile must declare at least one codec.')
  const standardFx = strings(raw.standardFx ?? raw.fxTypes, 'standardFx')
  const providers = Array.isArray(raw.providers)
    ? raw.providers.map((entry) => {
        if (typeof entry === 'string') return entry
        if (isObject(entry) && typeof entry.id === 'string') return entry.id
        throw new Error('providers entries must be strings or objects with an id.')
      })
    : []

  return {
    name: typeof raw.name === 'string' && raw.name.length > 0 ? raw.name : basename(path),
    codecs,
    standardFx,
    providers,
  }
}

/**
 * Check a fixture against a profile and the adapter under test.
 *
 * A fixture is skipped when the profile does not cover a capability it needs.
 * It fails loudly when the profile requires something the adapter does not
 * declare, so unsupported FX/providers are never silently ignored (CON-6).
 */
export function checkProfile(
  required: RequiredCapabilities,
  profile: CapabilityProfile,
  adapter: AdapterCapabilities,
): ProfileCheck {
  const missingProfileCodec = required.codecs.find((codec) => !profile.codecs.includes(codec))
  if (missingProfileCodec !== undefined) {
    return {
      ok: false,
      skipped: false,
      message: `profile "${profile.name}" does not include required codec "${missingProfileCodec}"`,
    }
  }
  const missingProfileFx = required.standardFx.find((type) => !profile.standardFx.includes(type))
  if (missingProfileFx !== undefined) {
    return {
      ok: true,
      skipped: true,
      message: `profile "${profile.name}" does not cover standard FX "${missingProfileFx}"`,
    }
  }
  const missingProfileProvider = required.providers.find(
    (provider) => !profile.providers.includes(provider),
  )
  if (missingProfileProvider !== undefined) {
    return {
      ok: true,
      skipped: true,
      message: `profile "${profile.name}" does not cover provider "${missingProfileProvider}"`,
    }
  }

  const missingAdapterCodec = required.codecs.find((codec) => !adapter.codecs.includes(codec))
  if (missingAdapterCodec !== undefined) {
    return {
      ok: false,
      skipped: false,
      message: `adapter does not support required codec "${missingAdapterCodec}"`,
    }
  }
  const missingAdapterFx = required.standardFx.find((type) => !adapter.standardFx.includes(type))
  if (missingAdapterFx !== undefined) {
    return {
      ok: false,
      skipped: false,
      message: `adapter does not support required standard FX "${missingAdapterFx}"`,
    }
  }
  const missingAdapterProvider = required.providers.find(
    (provider) => !adapter.providers.includes(provider),
  )
  if (missingAdapterProvider !== undefined) {
    return {
      ok: false,
      skipped: false,
      message: `adapter does not support required provider "${missingAdapterProvider}"`,
    }
  }

  return { ok: true, skipped: false, message: '' }
}
