/**
 * Decoded-buffer cache. Decoding happens once per path; voices share the buffers
 * (spec.md NFR-2: no file I/O or decode inside the audio path).
 */
export interface AudioLoader {
  load(path: string): Promise<ArrayBuffer>
}

export interface BufferCache {
  get(path: string): Promise<AudioBuffer>
  readonly size: number
}

export function createBufferCache(context: BaseAudioContext, loader: AudioLoader): BufferCache {
  const cache = new Map<string, Promise<AudioBuffer>>()

  const get = (path: string): Promise<AudioBuffer> => {
    const existing = cache.get(path)
    if (existing !== undefined) return existing

    const pending = loader
      .load(path)
      .then((data) => context.decodeAudioData(data))
      .catch((error: unknown) => {
        cache.delete(path)
        throw error
      })

    cache.set(path, pending)
    return pending
  }

  return {
    get,
    get size() {
      return cache.size
    },
  }
}
