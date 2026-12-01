import { closeSync, existsSync, openSync, readSync, statSync } from 'node:fs'

import { isBundleRelativePath } from '@sprout/core'
import type { Diagnostic } from '@sprout/core'

import { resolveAudioPath } from './audio-paths.js'
import type { AudioReference } from './audio-paths.js'

/** Enough for ID3 tags, Ogg identification headers and WAV fmt chunks. */
const HEADER_BYTES = 64 * 1024

export type AudioContainer = 'wav' | 'ogg' | 'flac' | 'mp3' | 'mp4' | 'unknown'

export type AudioCodec = 'pcm' | 'vorbis' | 'opus' | 'flac' | 'mp3' | 'aac' | 'unknown'

export interface AudioProbe {
  readonly container: AudioContainer
  readonly codec: AudioCodec
  /** 0 when the header does not carry it (for example AAC in MP4). */
  readonly sampleRate: number
  readonly channels: number
  /** 0 for compressed codecs. */
  readonly bitsPerSample: number
  readonly lossy: boolean
  /** Duration in seconds; 0 when the header does not carry it. */
  readonly duration: number
}

const ascii = (buffer: Buffer, offset: number, length: number): string =>
  buffer.toString('latin1', offset, offset + length)

const readPrefix = (path: string): Buffer => {
  const descriptor = openSync(path, 'r')
  try {
    const buffer = Buffer.alloc(HEADER_BYTES)
    const bytes = readSync(descriptor, buffer, 0, HEADER_BYTES, 0)
    return buffer.subarray(0, bytes)
  } finally {
    closeSync(descriptor)
  }
}

const unknownProbe = (container: AudioContainer, lossy = true): AudioProbe => ({
  container,
  codec: 'unknown',
  sampleRate: 0,
  channels: 0,
  bitsPerSample: 0,
  lossy,
  duration: 0,
})

function parseWav(buffer: Buffer): AudioProbe | null {
  let offset = 12
  let format = 0
  let channels = 0
  let sampleRate = 0
  let byteRate = 0
  let bitsPerSample = 0
  let dataSize = 0
  let foundFmt = false
  let foundData = false

  while (offset + 8 <= buffer.length) {
    const id = ascii(buffer, offset, 4)
    const size = buffer.readUInt32LE(offset + 4)

    if (id === 'fmt ' && offset + 24 <= buffer.length) {
      format = buffer.readUInt16LE(offset + 8)
      channels = buffer.readUInt16LE(offset + 10)
      sampleRate = buffer.readUInt32LE(offset + 12)
      byteRate = buffer.readUInt32LE(offset + 16)
      bitsPerSample = buffer.readUInt16LE(offset + 22)
      foundFmt = true
    }

    if (id === 'data') {
      dataSize = size
      foundData = true
    }

    if (foundFmt && foundData) break

    offset += 8 + size + (size % 2)
  }

  if (!foundFmt) return unknownProbe('wav', false)

  const pcm = format === 1 || (format === 0xfffe && (bitsPerSample === 16 || bitsPerSample === 24))

  return {
    container: 'wav',
    codec: pcm ? 'pcm' : 'unknown',
    sampleRate,
    channels,
    bitsPerSample,
    lossy: false,
    duration: byteRate > 0 ? dataSize / byteRate : 0,
  }
}

function parseOgg(buffer: Buffer): AudioProbe | null {
  if (buffer.length < 28) return null

  const payload = 27 + buffer[26]!
  if (buffer.length < payload + 12) return null

  if (ascii(buffer, payload, 7) === '\x01vorbis') {
    return {
      container: 'ogg',
      codec: 'vorbis',
      channels: buffer[payload + 11]!,
      sampleRate: buffer.readUInt32LE(payload + 12),
      bitsPerSample: 0,
      lossy: true,
      duration: 0,
    }
  }

  if (ascii(buffer, payload, 8) === 'OpusHead') {
    return {
      container: 'ogg',
      codec: 'opus',
      channels: buffer[payload + 9]!,
      sampleRate: 48000,
      bitsPerSample: 0,
      lossy: true,
      duration: 0,
    }
  }

  return unknownProbe('ogg')
}

function parseFlac(buffer: Buffer): AudioProbe | null {
  if (buffer.length < 8 + 34) return null
  if ((buffer[4]! & 0x7f) !== 0) return unknownProbe('flac', false)

  const packed = buffer.readBigUInt64BE(8 + 10)
  return {
    container: 'flac',
    codec: 'flac',
    sampleRate: Number(packed >> 44n),
    channels: Number((packed >> 41n) & 0x7n) + 1,
    bitsPerSample: Number((packed >> 36n) & 0x1fn) + 1,
    lossy: false,
    duration: 0,
  }
}

const MP3_RATES: Record<number, readonly number[]> = {
  3: [44100, 48000, 32000],
  2: [22050, 24000, 16000],
  0: [11025, 12000, 8000],
}

function parseMp3(buffer: Buffer): AudioProbe {
  let offset = 0

  if (ascii(buffer, 0, 3) === 'ID3' && buffer.length >= 10) {
    const size =
      ((buffer[6]! & 0x7f) << 21) |
      ((buffer[7]! & 0x7f) << 14) |
      ((buffer[8]! & 0x7f) << 7) |
      (buffer[9]! & 0x7f)
    offset = 10 + size
  }

  while (offset + 4 <= buffer.length) {
    if (buffer[offset] === 0xff && (buffer[offset + 1]! & 0xe0) === 0xe0) {
      const version = (buffer[offset + 1]! >> 3) & 0x3
      const rateIndex = (buffer[offset + 2]! >> 2) & 0x3
      const mode = (buffer[offset + 3]! >> 6) & 0x3
      const sampleRate = MP3_RATES[version]?.[rateIndex] ?? 0

      return {
        container: 'mp3',
        codec: 'mp3',
        sampleRate,
        channels: mode === 3 ? 1 : 2,
        bitsPerSample: 0,
        lossy: true,
        duration: 0,
      }
    }
    offset += 1
  }

  return {
    container: 'mp3',
    codec: 'mp3',
    sampleRate: 0,
    channels: 0,
    bitsPerSample: 0,
    lossy: true,
    duration: 0,
  }
}

const readTail = (path: string, maxBytes: number): Buffer => {
  const descriptor = openSync(path, 'r')
  try {
    const size = statSync(path).size
    const length = Math.min(size, maxBytes)
    const buffer = Buffer.alloc(length)
    readSync(descriptor, buffer, 0, length, size - length)
    return buffer
  } finally {
    closeSync(descriptor)
  }
}

/** Last Ogg page's granule position, read from the tail so large files stay cheap. */
const lastOggGranule = (path: string): number => {
  const marker = Buffer.from('OggS', 'latin1')
  const tail = readTail(path, 131_072)
  const index = tail.lastIndexOf(marker)
  if (index < 0 || index + 14 > tail.length) return 0

  const granule = tail.readBigInt64LE(index + 6)
  return granule > 0n ? Number(granule) : 0
}

/**
 * Sniff an audio file's container and codec from its header (spec.md BANK-13).
 * Returns `null` when the file is too short to identify.
 */
export function probeAudio(path: string): AudioProbe | null {
  const buffer = readPrefix(path)
  if (buffer.length < 12) return null

  if (ascii(buffer, 0, 4) === 'RIFF' && ascii(buffer, 8, 4) === 'WAVE') return parseWav(buffer)
  if (ascii(buffer, 0, 4) === 'OggS') {
    const probe = parseOgg(buffer)
    if (probe === null || probe.sampleRate === 0) return probe ?? unknownProbe('ogg')

    const granule = lastOggGranule(path)
    return { ...probe, duration: granule > 0 ? granule / probe.sampleRate : 0 }
  }
  if (ascii(buffer, 0, 4) === 'fLaC') return parseFlac(buffer) ?? unknownProbe('flac', false)
  if (ascii(buffer, 4, 4) === 'ftyp') {
    // MP4-family containers. Sprout does not support these codecs, so the exact
    // sample entry does not matter; report the common case for the diagnostic.
    return {
      container: 'mp4',
      codec: 'aac',
      sampleRate: 0,
      channels: 0,
      bitsPerSample: 0,
      lossy: true,
      duration: 0,
    }
  }
  if (ascii(buffer, 0, 3) === 'ID3') return parseMp3(buffer)
  if (buffer[0] === 0xff && (buffer[1]! & 0xe0) === 0xe0) return parseMp3(buffer)

  return unknownProbe('unknown')
}

/**
 * Probe every referenced file once and return the durations that could be read.
 * Used by the duration warnings; missing or unreadable files keep their own errors.
 */
export function collectAudioDurations(
  bundleDirectory: string,
  references: readonly AudioReference[],
): ReadonlyMap<string, number> {
  const durations = new Map<string, number>()
  const cache = new Map<string, AudioProbe | null>()

  for (const reference of references) {
    if (!isBundleRelativePath(reference.path)) continue

    const absolute = resolveAudioPath(bundleDirectory, reference.path)
    if (!existsSync(absolute)) continue

    let probe = cache.get(absolute)
    if (probe === undefined) {
      probe = probeAudio(absolute)
      cache.set(absolute, probe)
    }

    if (probe !== null && probe.duration > 0) durations.set(reference.path, probe.duration)
  }

  return durations
}

const extensionOf = (path: string): string => {
  const dot = path.lastIndexOf('.')
  return dot === -1 ? '' : path.slice(dot).toLowerCase()
}

const EXPECTED_CONTAINER: Record<string, AudioContainer> = {
  '.wav': 'wav',
  '.ogg': 'ogg',
  '.oga': 'ogg',
  '.opus': 'ogg',
  '.flac': 'flac',
  '.mp3': 'mp3',
  '.m4a': 'mp4',
  '.mp4': 'mp4',
  '.aac': 'mp4',
}

/** WAV PCM, Vorbis and the optional codecs from spec.md BANK-10. */
const SUPPORTED_CODECS = new Set<AudioCodec>(['pcm', 'vorbis', 'opus', 'flac', 'mp3'])

const describeFormat = (probe: AudioProbe): string => {
  const parts: string[] = [probe.codec]
  if (probe.sampleRate > 0) parts.push(`${probe.sampleRate} Hz`)
  if (probe.channels > 0) parts.push(`${probe.channels} ch`)
  if (probe.bitsPerSample > 0) parts.push(`${probe.bitsPerSample}-bit`)
  return parts.join(', ')
}

/**
 * Probe every referenced file and report missing files, container mismatches,
 * unsupported codecs, invalid uncompressed formats and unsafe lossy loops.
 *
 * Structural and path checks must have passed; references with illegal paths are
 * skipped because they cannot be resolved safely.
 */
export function validateAudio(
  bundleDirectory: string,
  references: readonly AudioReference[],
): Diagnostic[] {
  const diagnostics: Diagnostic[] = []
  const cache = new Map<string, AudioProbe | null>()

  for (const reference of references) {
    if (!isBundleRelativePath(reference.path)) continue

    const absolute = resolveAudioPath(bundleDirectory, reference.path)

    if (!existsSync(absolute)) {
      diagnostics.push({
        code: 'BANK_AUDIO_MISSING',
        severity: 'error',
        pointer: reference.pointer,
        message: `Audio file not found: "${reference.path}".`,
        hint: 'Export the bundle again, or add the referenced file (spec.md BANK-5).',
      })
      continue
    }

    let probe = cache.get(absolute)
    if (probe === undefined) {
      probe = probeAudio(absolute)
      cache.set(absolute, probe)
    }

    if (probe === null) {
      diagnostics.push({
        code: 'AUDIO_UNREADABLE',
        severity: 'error',
        pointer: reference.pointer,
        message: `Could not read an audio header from "${reference.path}".`,
      })
      continue
    }

    const expected = EXPECTED_CONTAINER[extensionOf(reference.path)]
    const opusMismatch = extensionOf(reference.path) === '.opus' && probe.codec !== 'opus'

    if ((expected !== undefined && probe.container !== expected) || opusMismatch) {
      diagnostics.push({
        code: 'AUDIO_CONTAINER_MISMATCH',
        severity: 'error',
        pointer: reference.pointer,
        message: `"${reference.path}" contains ${probe.container} data (${probe.codec}), which does not match its extension.`,
        hint: 'Rename the file to its real container, or re-encode it (spec.md BANK-13).',
      })
      continue
    }

    if (!SUPPORTED_CODECS.has(probe.codec)) {
      diagnostics.push({
        code: 'AUDIO_UNSUPPORTED_CODEC',
        severity: 'error',
        pointer: reference.pointer,
        message: `Audio codec "${probe.codec}" in "${reference.path}" is not supported by Sprout v1.`,
        hint: 'Use WAV or Ogg Vorbis; Opus, FLAC and MP3 are optional (spec.md BANK-10).',
      })
      continue
    }

    if (probe.container === 'wav' || probe.codec === 'pcm') {
      const problems: string[] = []
      if (probe.codec !== 'pcm') problems.push('not PCM')
      if (probe.sampleRate !== 48000) problems.push(`sample rate ${probe.sampleRate} Hz`)
      if (probe.bitsPerSample !== 16 && probe.bitsPerSample !== 24)
        problems.push(`${probe.bitsPerSample}-bit`)
      if (probe.channels < 1 || probe.channels > 2) problems.push(`${probe.channels} channels`)

      if (problems.length > 0) {
        diagnostics.push({
          code: 'AUDIO_INVALID_FORMAT',
          severity: 'error',
          pointer: reference.pointer,
          message: `WAV "${reference.path}" is invalid: ${problems.join(', ')}.`,
          hint: 'Uncompressed audio must be PCM, 48 kHz, 16- or 24-bit, mono or stereo (spec.md BANK-4).',
        })
      }
    } else if (probe.channels < 1 || probe.channels > 2) {
      diagnostics.push({
        code: 'AUDIO_INVALID_FORMAT',
        severity: 'error',
        pointer: reference.pointer,
        message: `"${reference.path}" has ${probe.channels} channels; mono or stereo is required.`,
      })
    }

    if (reference.looped && probe.codec === 'mp3') {
      diagnostics.push({
        code: 'AUDIO_GAPLESS_UNSAFE',
        severity: 'warning',
        pointer: reference.pointer,
        message: `"${reference.path}" is MP3 (${describeFormat(probe)}) used in a looping layer; encoder padding may click at the loop point.`,
        hint: 'Use Ogg Vorbis or Opus for looped audio (spec.md BANK-11).',
      })
    }
  }

  return diagnostics
}
