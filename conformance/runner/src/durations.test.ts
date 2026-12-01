import { readFileSync } from 'node:fs'
import { join } from 'node:path'
import { fileURLToPath } from 'node:url'

import type { Bank } from '@sprout/core'
import { describe, expect, it } from 'vitest'

import { oggDuration, readAudioDurations, wavDuration } from './durations.js'

const fixture = (name: string): string =>
  fileURLToPath(new URL(`../../fixtures/${name}`, import.meta.url))

describe('audio durations', () => {
  it('reads a 24-bit WAV duration from its fmt/data chunks', () => {
    const path = join(fixture('scatter-concurrency'), 'audio/tone.wav')
    expect(wavDuration(readFileSync(path))).toBeCloseTo(1, 3)
  })

  it('reads an Ogg Vorbis duration from the last granule', () => {
    const path = join(fixture('scatter-seed'), 'audio/tone.ogg')
    expect(oggDuration(readFileSync(path))).toBeCloseTo(1, 3)
  })

  it('keys every referenced audio path that exists in the bundle', () => {
    const directory = fixture('scatter-mid-span')
    const bank = JSON.parse(readFileSync(join(directory, 'bank.json'), 'utf8')) as Bank

    const durations = readAudioDurations(bank, directory)

    expect(Object.keys(durations)).toEqual(['audio/tone.ogg'])
    expect(durations['audio/tone.ogg']).toBeCloseTo(1, 3)
  })
})
