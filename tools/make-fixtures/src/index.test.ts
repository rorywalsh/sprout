import { describe, expect, it } from 'vitest'

import { generateFixtures } from './index.js'

describe('make-fixtures', () => {
  it('is a placeholder until T051', () => {
    expect(() => generateFixtures('fixtures')).toThrow(/not implemented/)
  })
})
