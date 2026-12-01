export * from './observe.js'
export * from './random.js'
export * from './scatter.js'
export * from './select.js'
export * from './transport.js'

export interface LoadOptions {
  /**
   * Seed for deterministic variation, cooldown and scatter selection.
   * See `spec.md` Q8 and SCT-2.
   */
  readonly seed?: number
}

export interface BankRuntime {
  readonly seed: number
}

/**
 * Load a bundle. Placeholder until T035; see `spec.md` EVT-9.
 */
export function load(_bundlePath: string, _options: LoadOptions = {}): BankRuntime {
  throw new Error('load() is not implemented yet (see tasks.md T035)')
}
