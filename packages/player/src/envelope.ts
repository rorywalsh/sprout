import type { Envelope, EnvelopePoint } from '@sprout/core'

const interpolate = (left: EnvelopePoint, right: EnvelopePoint, x: number): number => {
  const span = right.x - left.x
  const t = span <= 0 ? 0 : (x - left.x) / span

  switch (left.curve ?? 'linear') {
    case 'step':
      return left.value
    case 'smooth': {
      const smooth = t * t * (3 - 2 * t)
      return left.value + (right.value - left.value) * smooth
    }
    case 'exp': {
      if (left.value <= 0 || right.value <= 0) {
        return left.value + (right.value - left.value) * t
      }
      return left.value * Math.pow(right.value / left.value, t)
    }
    default:
      return left.value + (right.value - left.value) * t
  }
}

/**
 * Evaluate an envelope at `x` in its domain (parameter value, seconds or 0…1).
 * Values before the first point and after the last hold (spec.md ENV-5). The curve
 * of the left point shapes each interval (ENV-3). Disabled envelopes are the
 * caller's concern — it should keep the property's authored value.
 */
export function evaluateEnvelope(envelope: Envelope, x: number): number {
  const points = envelope.points
  if (points.length === 0) return 0

  const first = points[0]!
  if (x <= first.x) return first.value

  const last = points[points.length - 1]!
  if (x >= last.x) return last.value

  for (let index = 1; index < points.length; index += 1) {
    const left = points[index - 1]!
    const right = points[index]!
    if (x <= right.x) return interpolate(left, right, x)
  }

  return last.value
}
