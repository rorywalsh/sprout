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
  schemaVersion: '2.0.0',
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
    expect(runtime.supportedCodecs).toEqual(['wav', 'ogg'])
  })

  it('ignores stop requests for unknown voices', async () => {
    const fake = new FakeAudioContext()
    const runtime = await createRuntime(asAudioContext(fake), bankOf(action()), { loader })
    runtime.trigger('evt')
    const count = runtime.voices.size

    expect(() => runtime.stopVoice('missing')).not.toThrow()
    expect(() => runtime.stopTimeline('missing')).not.toThrow()
    expect(runtime.voices.size).toBe(count)
  })
})

const timelineBank = (loop = false): Bank => ({
  schemaVersion: '2.0.0',
  bankId: 'bank_timeline',
  name: 'Timeline',
  events: [
    {
      id: 'evt_bed',
      name: 'Bed',
      type: 'timeline',
      duration: 8,
      startSegmentId: 'a',
      segments: [
        { id: 'a', name: 'A', start: 0, end: 4, loop },
        { id: 'b', name: 'B', start: 4, end: 8, loop: false },
      ],
      layers: [{ id: 'lyr', audio: 'audio/a.ogg' }],
    },
  ],
})

const longLoader: AudioLoader = {
  async load() {
    return new ArrayBuffer(768000) // fake decode: 8 seconds
  },
}

describe('timeline audio', () => {
  it('schedules the start segment and the next pass before the boundary', async () => {
    const fake = new FakeAudioContext()
    const runtime = await createRuntime(asAudioContext(fake), timelineBank(), {
      loader: longLoader,
    })

    runtime.startTimeline('evt_bed', 0)
    expect(fake.sources).toHaveLength(1)
    expect(fake.sources[0]!.starts[0]).toEqual({ when: 0, offset: 0, duration: 4 })

    runtime.update(3.95)
    expect(fake.sources).toHaveLength(2)
    expect(fake.sources[1]!.starts[0]).toEqual({ when: 4, offset: 4, duration: 4 })
  })

  it('repeats a looping segment from its start', async () => {
    const fake = new FakeAudioContext()
    const runtime = await createRuntime(asAudioContext(fake), timelineBank(true), {
      loader: longLoader,
    })

    runtime.startTimeline('evt_bed', 0)
    runtime.update(3.95)

    expect(fake.sources[1]!.starts[0]).toEqual({ when: 4, offset: 0, duration: 4 })
  })

  it('crossfades when jumping to another segment', async () => {
    const fake = new FakeAudioContext()
    const runtime = await createRuntime(asAudioContext(fake), timelineBank(), {
      loader: longLoader,
    })

    const id = runtime.startTimeline('evt_bed', 0)
    runtime.goto(id, 'b', 1)

    expect(fake.sources[1]!.starts[0]).toEqual({ when: 1, offset: 4, duration: 4 })
    expect(fake.sources[0]!.stops).toContain(1.05)
    expect(
      fake.gains.some((node) => node.gain.events.some((event) => event.method === 'setValueCurve')),
    ).toBe(true)
  })

  it('bounds a hard switch with the edge fade instead of clicking (AC-22)', async () => {
    const bank: Bank = {
      ...timelineBank(),
      events: [
        {
          ...timelineBank().events[0]!,
          defaultCrossfadeSec: 0.5,
          edgeFadeSec: 0.005,
        },
      ],
    }
    const fake = new FakeAudioContext()
    const runtime = await createRuntime(asAudioContext(fake), bank, { loader: longLoader })

    const id = runtime.startTimeline('evt_bed', 0)
    runtime.goto(id, 'b', 1, { crossfadeSec: 0 })

    expect(fake.sources[1]!.starts[0]).toEqual({ when: 1, offset: 4, duration: 4 })
    expect(fake.sources[0]!.stops).toContain(1.005)
    expect(fake.sources[0]!.stops).not.toContain(1.5)
    expect(
      fake.gains.some((node) =>
        node.gain.events.some((event) => event.method === 'setValueCurve' && event.extra === 0.005),
      ),
    ).toBe(true)
  })

  it('finishes at the end of a non-looping timeline', async () => {
    const bank: Bank = {
      ...timelineBank(),
      events: [
        {
          ...timelineBank().events[0]!,
          segments: [{ id: 'a', name: 'A', start: 0, end: 4, loop: false }],
          startSegmentId: 'a',
        },
      ],
    }
    const fake = new FakeAudioContext()
    const runtime = await createRuntime(asAudioContext(fake), bank, { loader: longLoader })

    const id = runtime.startTimeline('evt_bed', 0)
    runtime.update(3.95)

    expect(runtime.isRunning(id)).toBe(false)
  })

  it('stops a timeline', async () => {
    const fake = new FakeAudioContext()
    const runtime = await createRuntime(asAudioContext(fake), timelineBank(), {
      loader: longLoader,
    })

    const id = runtime.startTimeline('evt_bed', 0)
    runtime.stopTimeline(id, 0.5)

    expect(runtime.isRunning(id)).toBe(false)
    expect(fake.sources[0]!.stops).toContain(0.55)
  })

  it('applies a spawnRate parameter on the next pass', async () => {
    const scatterBank: Bank = {
      schemaVersion: '2.0.0',
      bankId: 'bank_scatter_param',
      name: 'Scatter parameter',
      events: [
        {
          id: 'evt_rain',
          name: 'Rain',
          type: 'timeline',
          duration: 2,
          startSegmentId: 'seg',
          segments: [{ id: 'seg', name: 'Seg', start: 0, end: 2, loop: true }],
          layers: [
            {
              id: 'lyr',
              startTime: 0,
              duration: 2,
              scatter: {
                items: [{ id: 'a', audio: 'audio/a.ogg' }],
                spawnRate: 2,
                maxConcurrent: 64,
              },
            },
          ],
          parameters: [
            {
              id: 'p',
              name: 'density',
              defaultValue: 2,
              min: 0,
              max: 20,
              target: { scope: 'layer', layerId: 'lyr', property: 'spawnRate' },
            },
          ],
        },
      ],
    }

    const fake = new FakeAudioContext()
    const runtime = await createRuntime(asAudioContext(fake), scatterBank, { loader })

    runtime.startTimeline('evt_rain', 0)
    const initial = fake.sources.length
    expect(initial).toBeGreaterThan(0)

    runtime.setParameter('density', 20)
    runtime.update(1.95)

    expect(fake.sources.length - initial).toBeGreaterThan(initial)
  })

  it('caps scatter concurrency', async () => {
    const scatterBank: Bank = {
      schemaVersion: '2.0.0',
      bankId: 'bank_scatter_cap',
      name: 'Scatter cap',
      events: [
        {
          id: 'evt_rain',
          name: 'Rain',
          type: 'timeline',
          duration: 2,
          startSegmentId: 'seg',
          segments: [{ id: 'seg', name: 'Seg', start: 0, end: 2, loop: true }],
          layers: [
            {
              id: 'lyr',
              startTime: 0,
              duration: 2,
              scatter: {
                items: [{ id: 'a', audio: 'audio/a.ogg' }],
                spawnRate: 30,
                maxConcurrent: 1,
              },
            },
          ],
        },
      ],
    }

    const fake = new FakeAudioContext()
    const runtime = await createRuntime(asAudioContext(fake), scatterBank, { loader })

    runtime.startTimeline('evt_rain', 0)

    // One-second buffers at 30 spawns/s would schedule ~60 sources without the cap.
    expect(fake.sources.length).toBeLessThan(6)
  })
})
