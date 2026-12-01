import { readFileSync } from 'node:fs'
import { fileURLToPath } from 'node:url'

import type { Bank, Event } from '@sprout/core'
import { OfflineAudioContext as NodeOfflineAudioContext } from 'node-web-audio-api'
import { describe, expect, it } from 'vitest'

import type { AudioLoader } from './audio/buffers.js'
import { createRuntime } from './runtime.js'
import { asAudioContext, FakeAudioContext } from './testing/fake-context.js'

const SAMPLE_RATE = 48_000
const VOICES = 64
const LAYERS = 8

const ogg = readFileSync(
  fileURLToPath(
    new URL('../../../conformance/fixtures/scatter-seed/audio/tone.ogg', import.meta.url),
  ),
)

/** Minimal 16-bit mono WAV; the offline decoder only needs valid bytes. */
const encodeWav = (frequency: number, seconds = 1): Uint8Array => {
  const frames = Math.round(seconds * SAMPLE_RATE)
  const buffer = Buffer.alloc(44 + frames * 2)
  buffer.write('RIFF', 0, 'ascii')
  buffer.writeUInt32LE(36 + frames * 2, 4)
  buffer.write('WAVE', 8, 'ascii')
  buffer.write('fmt ', 12, 'ascii')
  buffer.writeUInt32LE(16, 16)
  buffer.writeUInt16LE(1, 20)
  buffer.writeUInt16LE(1, 22)
  buffer.writeUInt32LE(SAMPLE_RATE, 24)
  buffer.writeUInt32LE(SAMPLE_RATE * 2, 28)
  buffer.writeUInt16LE(2, 32)
  buffer.writeUInt16LE(16, 34)
  buffer.write('data', 36, 'ascii')
  buffer.writeUInt32LE(frames * 2, 40)

  for (let frame = 0; frame < frames; frame += 1) {
    const sample = Math.sin((2 * Math.PI * frequency * frame) / SAMPLE_RATE) * 0.2
    buffer.writeInt16LE(Math.round(sample * 32767), 44 + frame * 2)
  }

  return buffer
}

const files: Record<string, Uint8Array> = {}
for (let index = 0; index < LAYERS; index += 1) {
  // Four PCM and four Vorbis sources, as NFR-4 requires.
  files[`audio/t${index}.${index % 2 === 0 ? 'wav' : 'ogg'}`] =
    index % 2 === 0 ? encodeWav(200 + index * 100) : ogg
}

const stressBank = (): Bank => {
  const layers: Event['layers'] = Array.from({ length: LAYERS }, (_, index) => ({
    id: `lyr_${index}`,
    audio: `audio/t${index}.${index % 2 === 0 ? 'wav' : 'ogg'}`,
  }))

  layers.push({
    id: 'lyr_scatter',
    startTime: 0,
    duration: 2,
    scatter: {
      items: [{ id: 'drop', audio: 'audio/t1.ogg' }],
      spawnRate: 20,
      spawnRateRandom: 0.2,
      maxConcurrent: 8,
      maxSpawnCount: 40,
    },
  })

  return {
    schemaVersion: '1.0.0',
    bankId: 'bank_stress',
    name: 'Stress',
    events: [
      {
        id: 'evt',
        name: 'Event',
        type: 'action',
        maxVoices: VOICES,
        stealPolicy: 'reject',
        layers,
      },
    ],
  }
}

describe('performance stress', () => {
  it('renders 64 voices x 8 layers with high-rate scatter inside the real-time budget (NFR-4)', async () => {
    const duration = 2
    const context = new NodeOfflineAudioContext(2, SAMPLE_RATE * duration, SAMPLE_RATE)
    const loads: string[] = []
    const loader: AudioLoader = {
      async load(path: string) {
        loads.push(path)
        const bytes = files[path]
        if (bytes === undefined) throw new Error(`No audio for ${path}`)
        return bytes.slice().buffer as ArrayBuffer
      },
    }

    const setupStart = performance.now()
    const runtime = await createRuntime(context as unknown as BaseAudioContext, stressBank(), {
      seed: 1,
      loader,
    })
    for (let voice = 0; voice < VOICES; voice += 1) runtime.trigger('evt', 0)
    const renderStart = performance.now()

    const rendered = await context.startRendering()
    const renderMs = performance.now() - renderStart

    let peak = 0
    for (const sample of rendered.getChannelData(0)) peak = Math.max(peak, Math.abs(sample))

    expect(rendered.length).toBe(SAMPLE_RATE * duration)
    expect(peak).toBeGreaterThan(0.01)
    // Buffer reuse: one decode per unique path, not per voice or spawn.
    expect(new Set(loads).size).toBe(LAYERS)
    expect(loads).toHaveLength(LAYERS)
    // Four times headroom over the 4 s of setup + render budget on CI hardware.
    expect(renderMs).toBeLessThan(4_000)
    expect(performance.now() - setupStart).toBeLessThan(6_000)
  })

  it('does not grow the audio graph during scheduler ticks', async () => {
    const fake = new FakeAudioContext()
    const loader: AudioLoader = {
      async load() {
        return new ArrayBuffer(96_000)
      },
    }
    const runtime = await createRuntime(asAudioContext(fake), stressBank(), { seed: 1, loader })

    for (let voice = 0; voice < VOICES; voice += 1) runtime.trigger('evt', 0)

    const before = {
      sources: fake.sources.length,
      gains: fake.gains.length,
      filters: fake.filters.length,
      compressors: fake.compressors.length,
      delays: fake.delays.length,
    }

    const started = performance.now()
    for (let tick = 0; tick < 2_000; tick += 1) {
      runtime.update((tick / 2_000) * 1.5)
    }
    const elapsed = performance.now() - started

    expect(fake.sources.length).toBe(before.sources)
    expect(fake.gains.length).toBe(before.gains)
    expect(fake.filters.length).toBe(before.filters)
    expect(fake.compressors.length).toBe(before.compressors)
    expect(fake.delays.length).toBe(before.delays)
    expect(elapsed).toBeLessThan(2_000)
  })
})
