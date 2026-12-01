import { describe, expect, it } from 'vitest'

import { escapeJsonPointerSegment, isBundleRelativePath, toJsonPointer } from './paths.js'

describe('bundle paths', () => {
  it.each(['audio/step.wav', 'audio/sub/dir/rain.ogg', 'a.wav', 'audio/step_01.opus'])(
    'accepts %s',
    (path) => {
      expect(isBundleRelativePath(path)).toBe(true)
    },
  )

  it.each([
    '/etc/passwd',
    '../escape.wav',
    'audio/../../escape.wav',
    'audio\\step.wav',
    'C:/audio/step.wav',
    'Audio/Step.WAV',
    'audio//step.wav',
    '',
  ])('rejects %s', (path) => {
    expect(isBundleRelativePath(path)).toBe(false)
  })
})

describe('JSON pointers', () => {
  it('escapes ~ and / in segments', () => {
    expect(escapeJsonPointerSegment('a/b~c')).toBe('a~1b~0c')
  })

  it('builds a pointer from segments', () => {
    expect(toJsonPointer(['events', 1, 'layers', 0])).toBe('/events/1/layers/0')
  })

  it('uses the empty string for the document root', () => {
    expect(toJsonPointer([])).toBe('')
  })
})
