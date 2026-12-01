import { mkdtemp, readFile, rm } from 'node:fs/promises'
import { tmpdir } from 'node:os'
import { basename, join } from 'node:path'

import { afterAll, describe, expect, it } from 'vitest'

import {
  SAMPLE_RATE,
  WAV_BIT_DEPTH,
  encodeOgg,
  encodeWav,
  generateFixtures,
  synthesiseAssets,
} from './index.js'

const temporary: string[] = []

const makeTemporary = async (): Promise<string> => {
  const directory = await mkdtemp(join(tmpdir(), 'sprout-make-fixtures-'))
  temporary.push(directory)
  return directory
}

afterAll(async () => {
  await Promise.all(temporary.map((directory) => rm(directory, { recursive: true, force: true })))
})

describe('synthesiseAssets', () => {
  it('creates the known 48 kHz set with equal channel lengths', () => {
    const assets = synthesiseAssets()

    expect(assets.map((asset) => asset.name)).toEqual([
      'sine_1khz',
      'sweep_100hz_8khz',
      'noise_stereo',
      'impulse',
      'loop_1khz',
    ])

    for (const asset of assets) {
      expect(asset.sampleRate).toBe(SAMPLE_RATE)
      expect(asset.channels.length).toBeGreaterThan(0)

      const frames = asset.channels[0]!.length
      expect(frames).toBeGreaterThan(0)

      for (const channel of asset.channels) {
        expect(channel.length).toBe(frames)
        let inRange = true
        for (const sample of channel) {
          if (sample < -1 || sample > 1) inRange = false
        }
        expect(inRange).toBe(true)
      }
    }
  })

  it('is deterministic', () => {
    expect(synthesiseAssets()).toEqual(synthesiseAssets())
  })

  it('makes a stereo noise asset with decorrelated channels', () => {
    const noise = synthesiseAssets().find((asset) => asset.name === 'noise_stereo')!
    expect(noise.channels).toHaveLength(2)
    expect([...noise.channels[0]!.slice(0, 8)]).not.toEqual([...noise.channels[1]!.slice(0, 8)])
  })
})

describe('encodeWav', () => {
  const asset = synthesiseAssets().find((candidate) => candidate.name === 'sine_1khz')!

  it('writes a 24-bit PCM header', () => {
    const wav = Buffer.from(encodeWav(asset.channels, asset.sampleRate))
    const frames = asset.channels[0]!.length

    expect(wav.toString('ascii', 0, 4)).toBe('RIFF')
    expect(wav.toString('ascii', 8, 12)).toBe('WAVE')
    expect(wav.toString('ascii', 12, 16)).toBe('fmt ')
    expect(wav.readUInt16LE(20)).toBe(1)
    expect(wav.readUInt16LE(22)).toBe(1)
    expect(wav.readUInt32LE(24)).toBe(SAMPLE_RATE)
    expect(wav.readUInt16LE(34)).toBe(WAV_BIT_DEPTH)
    expect(wav.toString('ascii', 36, 40)).toBe('data')
    expect(wav.readUInt32LE(40)).toBe(frames * 3)
    expect(wav.length).toBe(44 + frames * 3)
  })

  it('is byte-identical across calls', () => {
    expect(encodeWav(asset.channels)).toEqual(encodeWav(asset.channels))
  })
})

describe('encodeOgg', () => {
  it('writes an Ogg stream and is byte-identical across calls', async () => {
    const asset = synthesiseAssets().find((candidate) => candidate.name === 'sine_1khz')!
    const [first, second] = await Promise.all([
      encodeOgg(asset.channels, asset.sampleRate),
      encodeOgg(asset.channels, asset.sampleRate),
    ])

    expect(Buffer.from(first).toString('ascii', 0, 4)).toBe('OggS')
    // The first page payload must be the Vorbis identification header, not stale encoder memory.
    const payload = 27 + first[26]!
    expect(Buffer.from(first).toString('latin1', payload, payload + 7)).toBe('\x01vorbis')
    expect(Buffer.from(second).equals(Buffer.from(first))).toBe(true)
  })
})

describe('generateFixtures', () => {
  it('regenerates byte-identical files', async () => {
    const first = await makeTemporary()
    const second = await makeTemporary()

    const firstFiles = await generateFixtures(first)
    const secondFiles = await generateFixtures(second)

    expect(firstFiles).toHaveLength(10)
    expect(secondFiles.map((file) => basename(file.path))).toEqual(
      firstFiles.map((file) => basename(file.path)),
    )

    for (const file of firstFiles) {
      const name = basename(file.path)
      const left = await readFile(join(first, name))
      const right = await readFile(join(second, name))
      expect(right.equals(left), `${name} should be byte-identical`).toBe(true)
    }
  })
})
