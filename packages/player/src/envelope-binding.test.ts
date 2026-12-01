import type { Bank } from '@sprout/core'
import { describe, expect, it } from 'vitest'

import type { AudioLoader } from './audio/buffers.js'
import { dbToGain } from './audio/fx.js'
import { createRuntime } from './runtime.js'
import { asAudioContext, FakeAudioContext } from './testing/fake-context.js'

const loader: AudioLoader = {
  async load() {
    return new ArrayBuffer(96000)
  },
}

const target = { scope: 'layer' as const, layerId: 'lyr', property: 'gainDb' as const }

describe('envelope bindings', () => {
  it('applies a parameter-domain envelope to the layer gain (AC-26)', async () => {
    const bank: Bank = {
      schemaVersion: '1.0.0',
      bankId: 'bank_param_envelope',
      name: 'Parameter envelope',
      events: [
        {
          id: 'evt',
          name: 'Event',
          type: 'action',
          layers: [{ id: 'lyr', audio: 'audio/a.ogg' }],
          parameters: [
            {
              id: 'p',
              name: 'throttle',
              defaultValue: 0.5,
              min: 0,
              max: 1,
              target,
              envelope: {
                enabled: true,
                domain: 'parameter',
                points: [
                  { x: 0, value: -36 },
                  { x: 1, value: 0, curve: 'smooth' },
                ],
              },
            },
          ],
        },
      ],
    }

    const fake = new FakeAudioContext()
    const runtime = await createRuntime(asAudioContext(fake), bank, { loader })
    runtime.trigger('evt', 0)
    runtime.setParameter('throttle', 0.5)
    runtime.setParameter('throttle', 1)

    const gains = fake.gains.flatMap((node) => node.gain.events)
    expect(
      gains.some(
        (event) => event.method === 'setTarget' && Math.abs(event.value - dbToGain(-18)) < 0.005,
      ),
    ).toBe(true)
    expect(
      gains.some(
        (event) => event.method === 'setTarget' && Math.abs(event.value - dbToGain(0)) < 0.001,
      ),
    ).toBe(true)
  })

  it('keeps a timeline envelope advancing through loop boundaries (AC-27)', async () => {
    const bank: Bank = {
      schemaVersion: '1.0.0',
      bankId: 'bank_timeline_envelope',
      name: 'Timeline envelope',
      events: [
        {
          id: 'evt',
          name: 'Event',
          type: 'timeline',
          duration: 12,
          startSegmentId: 'seg',
          segments: [{ id: 'seg', name: 'Seg', start: 0, end: 4, loop: true }],
          layers: [{ id: 'lyr', startTime: 0, duration: 12, audio: 'audio/a.ogg' }],
          parameters: [
            {
              id: 'p',
              name: 'level',
              defaultValue: -48,
              min: -48,
              max: 0,
              target,
              envelope: {
                enabled: true,
                domain: 'timeline_seconds',
                points: [
                  { x: 0, value: -48 },
                  { x: 12, value: 0 },
                ],
              },
            },
          ],
        },
      ],
    }

    const fake = new FakeAudioContext()
    const runtime = await createRuntime(asAudioContext(fake), bank, { loader })
    runtime.startTimeline('evt', 0)

    for (const time of [0, 2, 4, 6, 8, 10, 12, 16, 20]) runtime.update(time)

    const values = fake.gains
      .flatMap((node) => node.gain.events)
      .filter((event) => event.method === 'setTarget' && event.time > 0 && event.time <= 20)
      .sort((left, right) => left.time - right.time)

    expect(values.length).toBeGreaterThanOrEqual(5)
    for (let index = 1; index < values.length; index += 1) {
      expect(values[index]!.value).toBeGreaterThanOrEqual(values[index - 1]!.value)
    }

    const atEight = values.find((event) => event.time === 8)!
    const atFour = values.find((event) => event.time === 4)!
    expect(atEight.value).toBeGreaterThan(atFour.value)
    expect(values.at(-1)!.value).toBeCloseTo(dbToGain(0), 3)
  })
})
