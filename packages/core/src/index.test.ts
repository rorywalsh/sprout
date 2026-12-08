import { describe, expect, it } from 'vitest'

import { FORMAT_VERSION } from './index.js'

describe('core', () => {
  it('exposes the format version it implements', () => {
    expect(FORMAT_VERSION).toBe('2.0.0')
  })
})
