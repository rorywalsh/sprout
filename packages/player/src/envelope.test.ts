import type { Envelope } from '@sprout/core'
import { describe, expect, it } from 'vitest'

import { evaluateEnvelope } from './envelope.js'

const envelope = (
  points: Envelope['points'],
  domain: Envelope['domain'] = 'timeline_seconds',
): Envelope => ({
  enabled: true,
  domain,
  points,
})

describe('evaluateEnvelope', () => {
  it('interpolates linearly by default', () => {
    const value = evaluateEnvelope(
      envelope([
        { x: 0, value: 0 },
        { x: 1, value: 10 },
      ]),
      0.25,
    )
    expect(value).toBeCloseTo(2.5)
  })

  it('holds step curves', () => {
    const value = evaluateEnvelope(
      envelope([
        { x: 0, value: 0, curve: 'step' },
        { x: 1, value: 10 },
      ]),
      0.99,
    )
    expect(value).toBe(0)
  })

  it('uses smoothstep', () => {
    const value = evaluateEnvelope(
      envelope([
        { x: 0, value: 0, curve: 'smooth' },
        { x: 1, value: 10 },
      ]),
      0.5,
    )
    expect(value).toBeCloseTo(5)
  })

  it('interpolates exponentially when endpoints are positive', () => {
    const value = evaluateEnvelope(
      envelope([
        { x: 0, value: 1, curve: 'exp' },
        { x: 1, value: 100 },
      ]),
      0.5,
    )
    expect(value).toBeCloseTo(10)
  })

  it('falls back to linear for exp across a non-positive value', () => {
    const value = evaluateEnvelope(
      envelope([
        { x: 0, value: 0, curve: 'exp' },
        { x: 1, value: 10 },
      ]),
      0.5,
    )
    expect(value).toBeCloseTo(5)
  })

  it('holds before the first and after the last point', () => {
    const points = [
      { x: 1, value: 5 },
      { x: 2, value: 9 },
    ]

    expect(evaluateEnvelope(envelope(points), 0)).toBe(5)
    expect(evaluateEnvelope(envelope(points), 3)).toBe(9)
  })
})
