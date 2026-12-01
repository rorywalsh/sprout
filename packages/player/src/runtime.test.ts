import type { Bank, Event } from '@sprout/core'
import { describe, expect, it } from 'vitest'

import type { AudioLoader } from './audio/buffers.js'
import { createRuntime } from './runtime.js'
import { asAudioContext, FakeAudioContext } from './testing/fake-context.js'

const loader: AudioLoader = {
  async load() {
    return new ArrayBuffer(96000) // fake decode: 1 second
  },
}

const bankOf = (event: Event): Bank => ({
  schemaVersion: '1.0.0',
  bankId: 'bank_runtime',
  name: 'Runtime',
  events: [event],
})

const action = (overrides: Partial<Event> = {}): Event => ({
  id: 'evt',
  name: 'Event',
  type: 'action',
  layers: [{ id: 'lyr', audio: 'audio/a.ogg' }],
  ...overrides,
})

describe('web audio runtime', () => {
  it('plays an audio layer on trigger', async () => {
    const fake = new FakeAudioContext()
    const runtime = await createRuntime(asAudioContext(fake), bankOf(action()), { loader })

    expect(runtime.trigger('evt')).toBe(true)
    expect(fake.sources).toHaveLength(1)
    expect(fake.sources[0]!.starts[0]?.when).toBe(0)
    expect(fake.sources[0]!.buffer).not.toBeNull()
  })

  it('builds group FX chains', async () => {
    const fake = new FakeAudioContext()
    const runtime = await createRuntime(
      asAudioContext(fake),
      bankOf(
        action({
          groups: [
            {
              id: 'grp',
              name: 'Group',
              fx: [{ id: 'lpf', type: 'lowpass', params: { cutoffHz: 900 } }],
            },
          ],
          layers: [{ id: 'lyr', audio: 'audio/a.ogg', groupId: 'grp' }],
        }),
      ),
      { loader },
    )

    runtime.trigger('evt')

    expect(fake.filters).toHaveLength(1)
    expect(fake.filters[0]!.type).toBe('lowpass')
  })

  it('schedules scatter spawns', async () => {
    const fake = new FakeAudioContext()
    const runtime = await createRuntime(
      asAudioContext(fake),
      bankOf(
        action({
          layers: [
            {
              id: 'lyr',
              startTime: 0,
              duration: 2,
              scatter: {
                items: [
                  { id: 'a', audio: 'audio/a.ogg' },
                  { id: 'b', audio: 'audio/b.ogg' },
                ],
                spawnRate: 10,
              },
            },
          ],
        }),
      ),
      { loader },
    )

    runtime.trigger('evt')

    expect(fake.sources.length).toBeGreaterThan(2)
  })

  it('steals the oldest voice at the limit', async () => {
    const fake = new FakeAudioContext()
    const runtime = await createRuntime(
      asAudioContext(fake),
      bankOf(action({ maxVoices: 2, stealPolicy: 'oldest' })),
      { loader },
    )

    runtime.trigger('evt', 0)
    runtime.trigger('evt', 0.1)
    runtime.trigger('evt', 0.2)

    expect(fake.sources[0]!.stops.length).toBeGreaterThan(0)
    expect(runtime.voices.size).toBe(2)
  })

  it('rejects a trigger when the policy says so', async () => {
    const fake = new FakeAudioContext()
    const runtime = await createRuntime(
      asAudioContext(fake),
      bankOf(action({ maxVoices: 1, stealPolicy: 'reject' })),
      { loader },
    )

    expect(runtime.trigger('evt', 0)).toBe(true)
    expect(runtime.trigger('evt', 0.1)).toBe(false)
  })

  it('applies parameter changes to live bindings', async () => {
    const fake = new FakeAudioContext()
    const runtime = await createRuntime(
      asAudioContext(fake),
      bankOf(
        action({
          parameters: [
            {
              id: 'p',
              name: 'gain',
              defaultValue: 0,
              min: -96,
              max: 24,
              target: { scope: 'layer', layerId: 'lyr', property: 'gainDb' },
            },
          ],
        }),
      ),
      { loader },
    )

    runtime.trigger('evt')
    runtime.setParameter('gain', -12)

    const target = Math.pow(10, -12 / 20)
    expect(
      fake.gains.some((node) =>
        node.gain.events.some(
          (event) => event.method === 'setTarget' && Math.abs(event.value - target) < 0.01,
        ),
      ),
    ).toBe(true)
  })

  it('stops a voice', async () => {
    const fake = new FakeAudioContext()
    const runtime = await createRuntime(asAudioContext(fake), bankOf(action()), { loader })

    runtime.trigger('evt')
    const id = [...runtime.voices.keys()][0]!

    runtime.stopVoice(id)

    expect(fake.sources[0]!.stops.length).toBeGreaterThan(0)
    expect(runtime.voices.size).toBe(0)
  })

  it('reports supported FX types', async () => {
    const fake = new FakeAudioContext()
    const runtime = await createRuntime(asAudioContext(fake), bankOf(action()), { loader })

    expect(runtime.supportedFxTypes).toContain('lowpass')
    expect(runtime.supportedFxTypes).toContain('compressor')
  })
})
