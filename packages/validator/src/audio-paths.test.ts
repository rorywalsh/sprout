import { describe, expect, it } from 'vitest'

import { checkAudioPaths } from './audio-paths.js'

describe('audio paths', () => {
  it('rejects an absolute path that cannot come through schema validation (BANK_PATH_INVALID)', () => {
    const diagnostics = checkAudioPaths([
      { path: '/absolute.wav', pointer: '/events/0/layers/0/audio', looped: false },
    ])

    expect(diagnostics.map((diagnostic) => diagnostic.code)).toEqual(['BANK_PATH_INVALID'])
  })

  it('rejects traversal as an escape (BANK_PATH_ESCAPE)', () => {
    const diagnostics = checkAudioPaths([
      { path: '../outside.wav', pointer: '/events/0/layers/0/audio', looped: false },
    ])

    expect(diagnostics.map((diagnostic) => diagnostic.code)).toEqual(['BANK_PATH_ESCAPE'])
  })
})
