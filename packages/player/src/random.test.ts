import { describe, expect, it } from 'vitest'

import { createRng, hashSeed } from './random.js'

const sequence = (seed: number, count = 8): number[] => {
  const rng = createRng(seed)
  return Array.from({ length: count }, () => rng.next())
}

describe('createRng', () => {
  it('produces the same sequence for the same seed', () => {
    expect(sequence(42)).toEqual(sequence(42))
  })

  it('produces different sequences for different seeds', () => {
    expect(sequence(42)).not.toEqual(sequence(43))
  })

  it('stays within [0, 1)', () => {
    for (const value of sequence(7, 200)) {
      expect(value).toBeGreaterThanOrEqual(0)
      expect(value).toBeLessThan(1)
    }
  })

  it('keeps int within the requested bound', () => {
    const rng = createRng(9)
    for (let index = 0; index < 200; index += 1) {
      const value = rng.int(10)
      expect(value).toBeGreaterThanOrEqual(0)
      expect(value).toBeLessThan(10)
    }
  })
})

describe('hashSeed', () => {
  it('is stable for the same parts', () => {
    expect(hashSeed('evt', 'lyr', 2)).toBe(hashSeed('evt', 'lyr', 2))
  })

  it('separates different parts', () => {
    expect(hashSeed('evt', 'lyr', 2)).not.toBe(hashSeed('evt', 'lyr', 3))
  })
})
