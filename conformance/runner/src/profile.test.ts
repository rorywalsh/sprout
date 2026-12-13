import type { Bank } from '@sprout/core'
import { describe, expect, it } from 'vitest'

import type { AdapterCapabilities, CapabilityProfile } from './adapter.js'
import { checkProfile, requiredCapabilities } from './profile.js'

const bank = (events: unknown[]): Bank => ({ events }) as unknown as Bank

const mediaBank = bank([
  {
    id: 'evt_media',
    name: 'Media',
    type: 'action',
    layers: [
      { id: 'lyr', audio: 'audio/tone.wav' },
      { id: 'lyr2', audio: 'audio/tone.ogg' },
    ],
  },
])

const fxBank = bank([
  {
    id: 'evt_fx',
    name: 'FX',
    type: 'action',
    layers: [{ id: 'lyr', audio: 'audio/tone.wav' }],
    groups: [
      {
        id: 'grp',
        name: 'Group',
        fx: [{ id: 'fx_lp', type: 'lowpass', params: { cutoffHz: 1000 } }],
      },
    ],
  },
])

const providerBank = bank([
  {
    id: 'evt_provider',
    name: 'Provider',
    type: 'action',
    layers: [{ id: 'lyr', generator: { provider: 'cats.donkey', params: {} } }],
    extensions: { cats: { fx: [{ id: 'fx_tape', provider: 'cats.tape', params: {} }] } },
  },
])

const mediaProfile: CapabilityProfile = {
  name: 'media',
  codecs: ['wav', 'ogg'],
  standardFx: [],
  providers: [],
}
const standardProfile: CapabilityProfile = {
  ...mediaProfile,
  name: 'standard',
  standardFx: ['lowpass'],
}
const providerProfile: CapabilityProfile = {
  ...standardProfile,
  name: 'provider',
  providers: ['cats.donkey', 'cats.tape'],
}

const zeroFx: AdapterCapabilities = { codecs: ['wav', 'ogg'], standardFx: [], providers: [] }
const standardFx: AdapterCapabilities = {
  codecs: ['wav', 'ogg'],
  standardFx: ['lowpass'],
  providers: [],
}
const providerFx: AdapterCapabilities = {
  codecs: ['wav', 'ogg'],
  standardFx: ['lowpass'],
  providers: ['cats.donkey', 'cats.tape'],
}

describe('capability profiles', () => {
  it('collects codecs, standard FX and providers from a bank', () => {
    expect(requiredCapabilities(mediaBank)).toEqual({
      codecs: ['ogg', 'wav'],
      standardFx: [],
      providers: [],
    })
    expect(requiredCapabilities(fxBank)).toEqual({
      codecs: ['wav'],
      standardFx: ['lowpass'],
      providers: [],
    })
    expect(requiredCapabilities(providerBank)).toEqual({
      codecs: [],
      standardFx: [],
      providers: ['cats.donkey', 'cats.tape'],
    })
  })

  it('lets a zero-FX adapter pass the media profile', () => {
    const required = requiredCapabilities(mediaBank)
    const check = checkProfile(required, mediaProfile, zeroFx)
    expect(check.skipped).toBe(false)
    expect(check.ok).toBe(true)
  })

  it('skips standard-FX fixtures under the media profile', () => {
    const check = checkProfile(requiredCapabilities(fxBank), mediaProfile, standardFx)
    expect(check.skipped).toBe(true)
    expect(check.ok).toBe(true)
  })

  it('diagnoses a standard FX the adapter does not implement', () => {
    const check = checkProfile(requiredCapabilities(fxBank), standardProfile, zeroFx)
    expect(check.skipped).toBe(false)
    expect(check.ok).toBe(false)
    expect(check.message).toContain('lowpass')
  })

  it('diagnoses a provider the adapter does not implement', () => {
    const check = checkProfile(requiredCapabilities(providerBank), providerProfile, standardFx)
    expect(check.skipped).toBe(false)
    expect(check.ok).toBe(false)
    expect(check.message).toContain('cats.donkey')
  })

  it('passes when the adapter matches the provider profile', () => {
    const check = checkProfile(requiredCapabilities(providerBank), providerProfile, providerFx)
    expect(check.skipped).toBe(false)
    expect(check.ok).toBe(true)
  })
})
