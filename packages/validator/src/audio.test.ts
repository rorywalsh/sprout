import { fileURLToPath } from 'node:url'

import { describe, expect, it } from 'vitest'

import { validate } from './index.js'

const fixture = (name: string): string =>
  fileURLToPath(new URL(`../../../conformance/fixtures/${name}`, import.meta.url))

const codes = (name: string): string[] =>
  validate(fixture(name)).diagnostics.map((diagnostic) => diagnostic.code)

describe('audio validation', () => {
  it('accepts supported codecs with no diagnostics (AC-7)', () => {
    const result = validate(fixture('codecs'))

    expect(result.diagnostics).toEqual([])
    expect(result.ok).toBe(true)
  })

  it.each(['action-footsteps', 'music-stems', 'voice-phrase'])(
    'accepts the %s content fixture',
    (name) => {
      const result = validate(fixture(name))

      expect(result.diagnostics).toEqual([])
      expect(result.ok).toBe(true)
    },
  )

  it('rejects an unsupported codec (AC-9)', () => {
    const result = validate(fixture('unsupported-codec'))

    expect(result.ok).toBe(false)
    expect(codes('unsupported-codec')).toContain('AUDIO_UNSUPPORTED_CODEC')
  })

  it('rejects a container mismatch (AC-10)', () => {
    const result = validate(fixture('container-mismatch'))

    expect(result.ok).toBe(false)
    expect(codes('container-mismatch')).toContain('AUDIO_CONTAINER_MISMATCH')
  })

  it('warns about MP3 padding in a loop without failing (AC-8)', () => {
    const result = validate(fixture('gapless-mp3'))
    const warning = result.diagnostics.find(
      (diagnostic) => diagnostic.code === 'AUDIO_GAPLESS_UNSAFE',
    )

    expect(result.ok).toBe(true)
    expect(warning?.severity).toBe('warning')
  })

  it('rejects a WAV that is not 48 kHz (BANK-4)', () => {
    const result = validate(fixture('bad-wav'))

    expect(result.ok).toBe(false)
    expect(codes('bad-wav')).toContain('AUDIO_INVALID_FORMAT')
  })

  it('reports missing audio files (BANK-5)', () => {
    const result = validate(fixture('missing-audio'))

    expect(result.ok).toBe(false)
    expect(codes('missing-audio')).toContain('BANK_AUDIO_MISSING')
  })
})
