import { describe, expect, it } from 'vitest'

import { validate } from './index.js'

describe('validator', () => {
  it('is a placeholder until T025', () => {
    expect(() => validate('sprout')).toThrow(/not implemented/)
  })
})
