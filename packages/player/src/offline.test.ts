import { readFileSync } from 'node:fs'
import { fileURLToPath } from 'node:url'

import type { Bank, Event } from '@sprout/core'
import { OfflineAudioContext as NodeOfflineAudioContext } from 'node-web-audio-api'
import { describe, expect, it } from 'vitest'

import type { AudioLoader } from './audio/buffers.js'
import { createRuntime } from './runtime.js'
import type { Runtime } from './runtime.js'

const SAMPLE_RATE = 48_000

const fixtureAudio = (path: string): Uint8Array =>
  readFileSync(fileURLToPath(new URL(`../../../conformance/fixtures/${path}`, import.meta.url)))

const ascii = (buffer: Uint8Array, offset: number, text: string): void => {
  for (let index = 0; index < text.length; index += 1) {
    buffer[offset + index] = text.charCodeAt(index)
  }
}

/** Minimal 16-bit mono WAV, so the offline context can decode the test signal. */
const encodeWav = (samples: Float32Array, sampleRate = SAMPLE_RATE): Uint8Array => {
  const buffer = new Uint8Array(44 + samples.length * 2)
  const view = new DataView(buffer.buffer)
  ascii(buffer, 0, 'RIFF')
  view.setUint32(4, 36 + samples.length * 2, true)
  ascii(buffer, 8, 'WAVE')
  ascii(buffer, 12, 'fmt ')
  view.setUint32(16, 16, true)
  view.setUint16(20, 1, true)
  view.setUint16(22, 1, true)
  view.setUint32(24, sampleRate, true)
  view.setUint32(28, sampleRate * 2, true)
  view.setUint16(32, 2, true)
  view.setUint16(34, 16, true)
  ascii(buffer, 36, 'data')
  view.setUint32(40, samples.length * 2, true)

  for (let index = 0; index < samples.length; index += 1) {
    view.setInt16(44 + index * 2, Math.round(samples[index]! * 32767), true)
  }

  return buffer
}

const noise = (seconds: number, seed = 0x5eed): Float32Array => {
  const samples = new Float32Array(Math.round(seconds * SAMPLE_RATE))
  let state = seed >>> 0
  for (let index = 0; index < samples.length; index += 1) {
    state = (state + 0x6d2b79f5) >>> 0
    let t = state
    t = Math.imul(t ^ (t >>> 15), t | 1)
    t ^= t + Math.imul(t ^ (t >>> 7), t | 61)
    samples[index] = ((((t ^ (t >>> 14)) >>> 0) / 0x1_0000_0000) * 2 - 1) * 0.3
  }
  return samples
}

const sine = (seconds: number, frequency: number): Float32Array => {
  const samples = new Float32Array(Math.round(seconds * SAMPLE_RATE))
  for (let index = 0; index < samples.length; index += 1) {
    samples[index] = Math.sin((2 * Math.PI * frequency * index) / SAMPLE_RATE) * 0.5
  }
  return samples
}

const render = async (
  bank: Bank,
  audio: Readonly<Record<string, Uint8Array>>,
  duration: number,
  prepare: (runtime: Runtime) => void,
): Promise<Float32Array> => {
  const context = new NodeOfflineAudioContext(1, Math.ceil(duration * SAMPLE_RATE), SAMPLE_RATE)
  const loader: AudioLoader = {
    async load(path: string) {
      const bytes = audio[path]
      if (bytes === undefined) throw new Error(`No test audio for ${path}`)
      return bytes.slice().buffer as ArrayBuffer
    },
  }
  const runtime = await createRuntime(context as unknown as BaseAudioContext, bank, {
    seed: 7,
    loader,
  })

  prepare(runtime)

  const buffer = await context.startRendering()
  return buffer.getChannelData(0)
}

/** Energy at one frequency over a window; windows are 0.1 s so the bins are exact. */
const toneEnergy = (samples: Float32Array, startSeconds: number, frequency: number): number => {
  const length = Math.round(0.1 * SAMPLE_RATE)
  const start = Math.round(startSeconds * SAMPLE_RATE)
  const k = Math.round((length * frequency) / SAMPLE_RATE)
  const omega = (2 * Math.PI * k) / length
  const coefficient = 2 * Math.cos(omega)
  let s1 = 0
  let s2 = 0

  for (let index = 0; index < length; index += 1) {
    const s0 = samples[start + index]! + coefficient * s1 - s2
    s2 = s1
    s1 = s0
  }

  return s1 * s1 + s2 * s2 - coefficient * s1 * s2
}

const highRatio = (samples: Float32Array, startSeconds: number): number => {
  const high = toneEnergy(samples, startSeconds, 4000)
  const low = toneEnergy(samples, startSeconds, 500)
  return high / (high + low)
}

const actionBank = (layer: Event['layers'][number], extra: Partial<Event> = {}): Bank => ({
  schemaVersion: '1.0.0',
  bankId: 'bank_offline',
  name: 'Offline',
  events: [
    {
      id: 'evt',
      name: 'Event',
      type: 'action',
      layers: [layer],
      ...extra,
    },
  ],
})

describe('offline render', () => {
  it('plays an Ogg Vorbis asset (AC-7)', async () => {
    const samples = await render(
      actionBank({ id: 'lyr', audio: 'audio/tone.ogg' }),
      { 'audio/tone.ogg': fixtureAudio('scatter-seed/audio/tone.ogg') },
      1,
      (runtime) => runtime.trigger('evt', 0),
    )

    let energy = 0
    for (const sample of samples) energy += sample * sample
    expect(Math.sqrt(energy / samples.length)).toBeGreaterThan(0.1)
  })

  it('raises the spectral centroid as an FX cutoff envelope sweeps (AC-29)', async () => {
    const bank: Bank = {
      schemaVersion: '1.0.0',
      bankId: 'bank_sweep',
      name: 'Sweep',
      events: [
        {
          id: 'evt',
          name: 'Sweep',
          type: 'timeline',
          duration: 1,
          startSegmentId: 'seg',
          segments: [{ id: 'seg', name: 'Seg', start: 0, end: 1, loop: false }],
          fx: [{ id: 'lpf', type: 'lowpass', params: { cutoffHz: 200, q: 0.7 } }],
          layers: [{ id: 'lyr', startTime: 0, duration: 1, audio: 'audio/noise.wav' }],
          parameters: [
            {
              id: 'p_cutoff',
              name: 'cutoff',
              defaultValue: 200,
              min: 20,
              max: 20000,
              target: { scope: 'fx', groupId: 'master', fxId: 'lpf', property: 'cutoffHz' },
              envelope: {
                enabled: true,
                domain: 'timeline_seconds',
                points: [
                  { x: 0, value: 200 },
                  { x: 1, value: 8000 },
                ],
              },
            },
          ],
        },
      ],
    }

    const samples = await render(bank, { 'audio/noise.wav': encodeWav(noise(1)) }, 1, (runtime) => {
      runtime.startTimeline('evt', 0)
      for (let time = 0; time <= 1; time += 0.01) runtime.update(time)
    })

    const early = highRatio(samples, 0.1)
    const late = highRatio(samples, 0.8)
    expect(highRatio(samples, 0.5)).toBeGreaterThan(early)
    expect(late).toBeGreaterThan(early * 1.5)
  })

  it('attenuates high frequencies through a group lowpass (AC-30)', async () => {
    const signal = encodeWav(noise(1))
    const bypass = await render(
      actionBank({ id: 'lyr', audio: 'audio/noise.wav' }),
      { 'audio/noise.wav': signal },
      1,
      (runtime) => runtime.trigger('evt', 0),
    )
    const grouped = await render(
      actionBank(
        { id: 'lyr', audio: 'audio/noise.wav', groupId: 'grp' },
        {
          groups: [
            {
              id: 'grp',
              name: 'Group',
              fx: [{ id: 'lpf', type: 'lowpass', params: { cutoffHz: 1000, q: 0.7 } }],
            },
          ],
        },
      ),
      { 'audio/noise.wav': signal },
      1,
      (runtime) => runtime.trigger('evt', 0),
    )

    expect(toneEnergy(bypass, 0.2, 4000)).toBeGreaterThan(toneEnergy(grouped, 0.2, 4000) * 2)
  })

  it('keeps a crossfadeSec: 0 jump below the click threshold (AC-22)', async () => {
    const bank: Bank = {
      schemaVersion: '1.0.0',
      bankId: 'bank_hard_switch',
      name: 'Hard switch',
      events: [
        {
          id: 'evt',
          name: 'Bed',
          type: 'timeline',
          duration: 1,
          startSegmentId: 'a',
          defaultCrossfadeSec: 0.5,
          edgeFadeSec: 0.005,
          segments: [
            { id: 'a', name: 'A', start: 0, end: 0.5, loop: false },
            { id: 'b', name: 'B', start: 0.5, end: 1, loop: false },
          ],
          layers: [{ id: 'lyr', startTime: 0, duration: 1, audio: 'audio/tone.wav' }],
        },
      ],
    }

    const samples = await render(
      bank,
      { 'audio/tone.wav': encodeWav(sine(1, 333)) },
      1,
      (runtime) => {
        const id = runtime.startTimeline('evt', 0)
        runtime.goto(id, 'b', 0.5, { crossfadeSec: 0 })
      },
    )

    let peak = 0
    const start = Math.round(0.48 * SAMPLE_RATE)
    const end = Math.round(0.52 * SAMPLE_RATE)
    for (let index = start + 1; index < end; index += 1) {
      peak = Math.max(peak, Math.abs(samples[index]! - samples[index - 1]!))
    }

    expect(peak).toBeLessThan(0.05)
  })
})
