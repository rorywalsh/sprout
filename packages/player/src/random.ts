/** Deterministic pseudo-random source used by selection and scatter (spec.md Q8). */
export interface Rng {
  /** Uniform value in [0, 1). */
  next(): number
  /** Uniform integer in [0, maxExclusive). */
  int(maxExclusive: number): number
}

const rotl = (value: number, bits: number): number =>
  ((value << bits) | (value >>> (32 - bits))) >>> 0

const splitmix32 = (seed: number): (() => number) => {
  let state = seed >>> 0

  return () => {
    state = (state + 0x9e3779b9) >>> 0
    let value = state
    value = Math.imul(value ^ (value >>> 16), 0x21f0aaad) >>> 0
    value = Math.imul(value ^ (value >>> 15), 0x735a2d97) >>> 0
    return (value ^ (value >>> 15)) >>> 0
  }
}

/**
 * xoshiro128** seeded through splitmix32. Small, fast and stable across platforms,
 * which is what the fixtures compare (AC-11).
 */
export function createRng(seed: number): Rng {
  const split = splitmix32(seed)
  let s0 = split()
  let s1 = split()
  let s2 = split()
  let s3 = split()

  if ((s0 | s1 | s2 | s3) === 0) s0 = 1

  const next = (): number => {
    const result = Math.imul(rotl(Math.imul(s1, 5), 7), 9) >>> 0
    const shift = (s1 << 9) >>> 0

    s2 = (s2 ^ s0) >>> 0
    s3 = (s3 ^ s1) >>> 0
    s1 = (s1 ^ s2) >>> 0
    s0 = (s0 ^ s3) >>> 0
    s2 = (s2 ^ shift) >>> 0
    s3 = rotl(s3, 11)

    return result / 4294967296
  }

  return {
    next,
    int: (maxExclusive: number) => (maxExclusive <= 0 ? 0 : Math.floor(next() * maxExclusive)),
  }
}

/** FNV-1a over the parts, so a seed can carry event, layer and pass identity (SCT-2). */
export function hashSeed(...parts: readonly (string | number)[]): number {
  let hash = 0x811c9dc5

  for (const part of parts) {
    const text = String(part)
    for (let index = 0; index < text.length; index += 1) {
      hash ^= text.charCodeAt(index)
      hash = Math.imul(hash, 0x01000193) >>> 0
    }
    hash ^= 0x2f
    hash = Math.imul(hash, 0x01000193) >>> 0
  }

  return hash >>> 0
}
