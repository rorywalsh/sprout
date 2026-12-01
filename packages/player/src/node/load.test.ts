import { fileURLToPath } from 'node:url'

import { describe, expect, it } from 'vitest'

import { BankLoadError, loadBankFromDirectory } from './load.js'

const fixture = (name: string): string =>
  fileURLToPath(new URL(`../../../../conformance/fixtures/${name}`, import.meta.url))

describe('loadBankFromDirectory', () => {
  it('loads a valid bundle', () => {
    const loaded = loadBankFromDirectory(fixture('action-footsteps'))

    expect(loaded.bank.events).toHaveLength(1)
    expect(loaded.warnings).toEqual([])
  })

  it('rejects an invalid bundle with diagnostics', () => {
    expect(() => loadBankFromDirectory(fixture('missing-audio'))).toThrow(BankLoadError)

    try {
      loadBankFromDirectory(fixture('missing-audio'))
    } catch (error) {
      const loadError = error as BankLoadError
      expect(loadError.diagnostics.map((diagnostic) => diagnostic.code)).toContain(
        'BANK_AUDIO_MISSING',
      )
    }
  })
})
