import { describe, expect, it } from 'vitest'

import { createBufferCache } from './buffers.js'
import type { AudioLoader } from './buffers.js'
import { asAudioContext, FakeAudioContext } from '../testing/fake-context.js'

describe('buffer cache', () => {
  it('decodes each path once and reuses the promise', async () => {
    let loads = 0
    const loader: AudioLoader = {
      async load() {
        loads += 1
        return new ArrayBuffer(48000)
      },
    }
    const fake = new FakeAudioContext()
    const cache = createBufferCache(asAudioContext(fake), loader)

    const [first, second] = await Promise.all([cache.get('audio/a.ogg'), cache.get('audio/a.ogg')])

    expect(loads).toBe(1)
    expect(first).toBe(second)
    expect(cache.size).toBe(1)
  })

  it('does not cache a failed decode', async () => {
    let attempts = 0
    const loader: AudioLoader = {
      async load() {
        attempts += 1
        if (attempts === 1) throw new Error('missing')
        return new ArrayBuffer(48000)
      },
    }
    const fake = new FakeAudioContext()
    const cache = createBufferCache(asAudioContext(fake), loader)

    await expect(cache.get('audio/a.ogg')).rejects.toThrow('missing')
    await expect(cache.get('audio/a.ogg')).resolves.toBeDefined()
    expect(attempts).toBe(2)
  })
})
