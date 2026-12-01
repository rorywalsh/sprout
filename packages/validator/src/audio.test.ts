import { fileURLToPath } from 'node:url'

import { describe, expect, it } from 'vitest'

import { validate } from './index.js'

import { probeAudio } from './audio.js'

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

  it.each(['action-footsteps', 'voice-phrase'])('accepts the %s content fixture', (name) => {
    const result = validate(fixture(name))

    expect(result.diagnostics).toEqual([])
    expect(result.ok).toBe(true)
  })

  it('accepts music stems whose layer duration intentionally truncates the source', () => {
    const result = validate(fixture('music-stems'))

    expect(result.ok).toBe(true)
    expect(
      result.diagnostics.every((diagnostic) => diagnostic.code === 'LAY_DURATION_TRUNCATED'),
    ).toBe(true)
    expect(result.diagnostics[0]?.message).toMatch(/lasts 16\.00 s.*is \d+\.\d\d s/)
  })

  it('reads WAV and Ogg durations from the probe', () => {
    expect(probeAudio(fixture('action-shuffle/audio/tone.wav'))?.duration).toBeCloseTo(0.2, 2)
    expect(probeAudio(fixture('scatter-seed/audio/tone.ogg'))?.duration).toBeCloseTo(1, 2)
  })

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

  it('warns when a layer truncates its source and names both lengths (T090)', () => {
    const result = validate(fixture('invalid/LAY_DURATION_TRUNCATED'))
    const warning = result.diagnostics.find(
      (diagnostic) => diagnostic.code === 'LAY_DURATION_TRUNCATED',
    )

    expect(result.ok).toBe(true)
    expect(warning?.message).toMatch(/lasts 0\.50 s/)
    expect(warning?.message).toMatch(/is 1\.00 s/)
  })

  it('warns when concurrent items differ by more than 50 ms (Q7)', () => {
    const result = validate(fixture('invalid/PLA_CONCURRENT_UNEQUAL'))
    const warning = result.diagnostics.find(
      (diagnostic) => diagnostic.code === 'PLA_CONCURRENT_UNEQUAL',
    )

    expect(result.ok).toBe(true)
    expect(warning?.message).toMatch(/0\.20 s/)
    expect(warning?.message).toMatch(/1\.00 s/)
  })
})
