import { mkdir, writeFile } from 'node:fs/promises'
import { join } from 'node:path'

import { createOggEncoder } from 'wasm-media-encoders'

/** Every generated asset is 48 kHz (plan.md §7.3). */
export const SAMPLE_RATE = 48_000

/** 24-bit PCM matches the uncompressed fixtures described in `conformance/fixtures/codecs`. */
export const WAV_BIT_DEPTH = 24

/** Vorbis quality used for every generated Ogg file; changing it changes the bytes. */
export const OGG_VBR_QUALITY = 5

export interface FixtureAsset {
  readonly name: string
  readonly sampleRate: number
  readonly channels: readonly Float32Array[]
}

export interface GeneratedFile {
  readonly path: string
  readonly bytes: number
}

interface AssetSpec {
  readonly name: string
  readonly durationSec: number
  readonly channels: 1 | 2
  readonly render: () => Float32Array[]
}

const framesFor = (durationSec: number, sampleRate = SAMPLE_RATE): number =>
  Math.round(durationSec * sampleRate)

const sine = (frequency: number, durationSec: number, amplitude: number): Float32Array => {
  const frames = framesFor(durationSec)
  const samples = new Float32Array(frames)

  for (let frame = 0; frame < frames; frame += 1) {
    samples[frame] = Math.sin((2 * Math.PI * frequency * frame) / SAMPLE_RATE) * amplitude
  }

  return samples
}

/** Linear chirp; the instantaneous frequency moves from `fromHz` to `toHz` over the asset. */
const sweep = (
  fromHz: number,
  toHz: number,
  durationSec: number,
  amplitude: number,
): Float32Array => {
  const frames = framesFor(durationSec)
  const samples = new Float32Array(frames)
  const duration = frames / SAMPLE_RATE

  for (let frame = 0; frame < frames; frame += 1) {
    const t = frame / SAMPLE_RATE
    const phase = 2 * Math.PI * (fromHz * t + ((toHz - fromHz) * t * t) / (2 * duration))
    samples[frame] = Math.sin(phase) * amplitude
  }

  return samples
}

/** mulberry32: tiny, seedable and bit-identical across platforms. */
const createRandom = (seed: number): (() => number) => {
  let state = seed >>> 0
  return () => {
    state = (state + 0x6d2b79f5) >>> 0
    let t = state
    t = Math.imul(t ^ (t >>> 15), t | 1)
    t ^= t + Math.imul(t ^ (t >>> 7), t | 61)
    return ((t ^ (t >>> 14)) >>> 0) / 0x1_0000_0000
  }
}

const noise = (seed: number, durationSec: number, amplitude: number): Float32Array => {
  const frames = framesFor(durationSec)
  const samples = new Float32Array(frames)
  const random = createRandom(seed)

  for (let frame = 0; frame < frames; frame += 1) {
    samples[frame] = (random() * 2 - 1) * amplitude
  }

  return samples
}

const impulse = (durationSec: number): Float32Array => {
  const samples = new Float32Array(framesFor(durationSec))
  const at = Math.round(framesFor(0.05))
  if (at < samples.length) samples[at] = 1
  return samples
}

const SPECS: readonly AssetSpec[] = [
  {
    name: 'sine_1khz',
    durationSec: 1,
    channels: 1,
    render: () => [sine(1000, 1, 0.5)],
  },
  {
    name: 'sweep_100hz_8khz',
    durationSec: 1,
    channels: 1,
    render: () => [sweep(100, 8000, 1, 0.5)],
  },
  {
    name: 'noise_stereo',
    durationSec: 1,
    channels: 2,
    render: () => [noise(0x5eed, 1, 0.3), noise(0xbeef, 1, 0.3)],
  },
  {
    name: 'impulse',
    durationSec: 0.2,
    channels: 1,
    render: () => [impulse(0.2)],
  },
  {
    // Exactly 500 cycles in 0.5 s at 48 kHz, so the loop seam is sample-continuous.
    name: 'loop_1khz',
    durationSec: 0.5,
    channels: 1,
    render: () => [sine(1000, 0.5, 0.5)],
  },
]

export const synthesiseAssets = (): FixtureAsset[] =>
  SPECS.map((spec) => {
    const channels = spec.render()
    const frames = framesFor(spec.durationSec)

    if (channels.length !== spec.channels) {
      throw new Error(
        `${spec.name} rendered ${channels.length} channel(s), expected ${spec.channels}.`,
      )
    }

    for (const channel of channels) {
      if (channel.length !== frames) {
        throw new Error(`${spec.name} rendered ${channel.length} frame(s), expected ${frames}.`)
      }
    }

    return { name: spec.name, sampleRate: SAMPLE_RATE, channels }
  })

const clamp = (value: number, min: number, max: number): number =>
  Math.min(max, Math.max(min, value))

/** Encode planar float samples as a little-endian PCM WAV file. */
export function encodeWav(
  channels: readonly Float32Array[],
  sampleRate = SAMPLE_RATE,
  bitDepth = WAV_BIT_DEPTH,
): Uint8Array {
  const channelCount = channels.length
  const frames = channels[0]?.length ?? 0
  if (channelCount === 0) throw new Error('WAV needs at least one channel.')
  if (bitDepth !== 16 && bitDepth !== 24) throw new Error(`Unsupported WAV bit depth ${bitDepth}.`)

  for (const channel of channels) {
    if (channel.length !== frames) throw new Error('WAV channels must have equal length.')
  }

  const bytesPerSample = bitDepth / 8
  const blockAlign = channelCount * bytesPerSample
  const dataSize = frames * blockAlign
  const buffer = Buffer.alloc(44 + dataSize)

  buffer.write('RIFF', 0, 'ascii')
  buffer.writeUInt32LE(36 + dataSize, 4)
  buffer.write('WAVE', 8, 'ascii')
  buffer.write('fmt ', 12, 'ascii')
  buffer.writeUInt32LE(16, 16)
  buffer.writeUInt16LE(1, 20) // PCM
  buffer.writeUInt16LE(channelCount, 22)
  buffer.writeUInt32LE(sampleRate, 24)
  buffer.writeUInt32LE(sampleRate * blockAlign, 28)
  buffer.writeUInt16LE(blockAlign, 32)
  buffer.writeUInt16LE(bitDepth, 34)
  buffer.write('data', 36, 'ascii')
  buffer.writeUInt32LE(dataSize, 40)

  let offset = 44

  for (let frame = 0; frame < frames; frame += 1) {
    for (const channel of channels) {
      const value = clamp(channel[frame]!, -1, 1)

      if (bitDepth === 16) {
        buffer.writeInt16LE(Math.round(value * 32767), offset)
        offset += 2
      } else if (bitDepth === 24) {
        buffer.writeIntLE(Math.round(value * 8_388_607), offset, 3)
        offset += 3
      } else {
        throw new Error(`Unsupported WAV bit depth ${bitDepth}.`)
      }
    }
  }

  return new Uint8Array(buffer)
}

/**
 * Encode planar float samples as Ogg Vorbis. `serial` is fixed so regenerating the same
 * asset produces the same bytes; VBR quality is pinned for the same reason.
 */
export async function encodeOgg(
  channels: readonly Float32Array[],
  sampleRate = SAMPLE_RATE,
  serial = 1,
): Promise<Uint8Array> {
  if (channels.length !== 1 && channels.length !== 2) {
    throw new Error('Vorbis encoding supports one or two channels.')
  }

  const encoder = await createOggEncoder()
  encoder.configure({
    sampleRate,
    channels: channels.length,
    vbrQuality: OGG_VBR_QUALITY,
    oggSerialNo: serial,
  })

  // encode() returns a view into WASM memory that finalize() may overwrite; copy it first.
  const head = Uint8Array.from(encoder.encode(channels))
  const tail = encoder.finalize()
  const output = new Uint8Array(head.length + tail.length)
  output.set(head)
  output.set(tail, head.length)
  return output
}

/**
 * Write every synthetic asset as `<name>.wav` and `<name>.ogg` under `outDir`.
 * Regenerating into the same directory yields byte-identical files (T051).
 */
export async function generateFixtures(outDir: string): Promise<GeneratedFile[]> {
  const assets = synthesiseAssets()
  await mkdir(outDir, { recursive: true })

  const files: GeneratedFile[] = []

  for (const [index, asset] of assets.entries()) {
    const wav = encodeWav(asset.channels, asset.sampleRate)
    const wavPath = join(outDir, `${asset.name}.wav`)
    await writeFile(wavPath, wav)
    files.push({ path: wavPath, bytes: wav.length })

    const ogg = await encodeOgg(asset.channels, asset.sampleRate, index + 1)
    const oggPath = join(outDir, `${asset.name}.ogg`)
    await writeFile(oggPath, ogg)
    files.push({ path: oggPath, bytes: ogg.length })
  }

  return files
}
