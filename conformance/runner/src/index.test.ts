import { describe, expect, it } from 'vitest'

import { runFixture } from './index.js'

describe('conformance runner', () => {
  it('is a placeholder until T057', () => {
    expect(() => runFixture({ id: 'smoke', directory: 'smoke' })).toThrow(/not implemented/)
  })
})
