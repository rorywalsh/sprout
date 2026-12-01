import { readFileSync } from 'node:fs'
import { join } from 'node:path'

import type { Bank } from '@sprout/core'

const ascii = (buffer: Buffer, offset: number, length: number): string =>
  buffer.toString('latin1', offset, offset + length)

/** Duration of a PCM WAV file, from the fmt/data chunks. */
export function wavDuration(buffer: Buffer): number | undefined {
  if (buffer.length < 12 || ascii(buffer, 0, 4) !== 'RIFF' || ascii(buffer, 8, 4) !== 'WAVE') {
    return undefined
  }

  let offset = 12
  let byteRate: number | undefined

  while (offset + 8 <= buffer.length) {
    const id = ascii(buffer, offset, 4)
    const size = buffer.readUInt32LE(offset + 4)

    if (id === 'fmt ' && offset + 20 <= buffer.length) {
      byteRate = buffer.readUInt32LE(offset + 16)
    }

    if (id === 'data') {
      return byteRate === undefined || byteRate === 0 ? undefined : size / byteRate
    }

    offset += 8 + size + (size % 2)
  }

  return undefined
}

/** Duration of an Ogg file, from the last page granule and the Vorbis sample rate. */
export function oggDuration(buffer: Buffer): number | undefined {
  if (buffer.length < 27 || ascii(buffer, 0, 4) !== 'OggS') return undefined

  let offset = 0
  let sampleRate: number | undefined
  let lastGranule = 0n

  while (offset + 27 <= buffer.length && ascii(buffer, offset, 4) === 'OggS') {
    const segments = buffer[offset + 26]!
    const table = offset + 27
    if (table + segments > buffer.length) break

    const payload = table + segments
    const granule = buffer.readBigInt64LE(offset + 6)
    if (granule > lastGranule) lastGranule = granule

    if (
      sampleRate === undefined &&
      payload + 16 <= buffer.length &&
      ascii(buffer, payload, 7) === '\x01vorbis'
    ) {
      sampleRate = buffer.readUInt32LE(payload + 12)
    }

    let size = 0
    for (let index = 0; index < segments; index += 1) size += buffer[table + index]!

    offset = payload + size
  }

  if (sampleRate === undefined || sampleRate === 0 || lastGranule <= 0n) return undefined
  return Number(lastGranule) / sampleRate
}

const audioPaths = (bank: Bank): string[] => {
  const paths = new Set<string>()

  for (const event of bank.events) {
    for (const layer of event.layers) {
      if (layer.audio !== undefined) paths.add(layer.audio)
      for (const item of layer.playlist?.items ?? []) paths.add(item.audio)
      for (const item of layer.scatter?.items ?? []) paths.add(item.audio)
    }
  }

  return [...paths]
}

/**
 * Read durations for every audio path a scatter layer could spawn. Failures are
 * ignored: the headless runtime treats an unknown duration as zero, which disables
 * overlap accounting rather than guessing.
 */
export function readAudioDurations(bank: Bank, bundle: string): Readonly<Record<string, number>> {
  const durations: Record<string, number> = {}

  for (const path of audioPaths(bank)) {
    let buffer: Buffer

    try {
      buffer = readFileSync(join(bundle, path))
    } catch {
      continue
    }

    const duration = wavDuration(buffer) ?? oggDuration(buffer)
    if (duration !== undefined) durations[path] = duration
  }

  return durations
}
