import { describe, expect, it } from 'vitest'

import { load } from './index.js'

describe('player', () => {
  it('is a placeholder until T035', () => {
    expect(() => load('sprout')).toThrow(/not implemented/)
  })
})
