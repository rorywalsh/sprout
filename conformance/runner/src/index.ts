export interface FixtureCase {
  /** Directory name under `conformance/fixtures/`, for example `action-shuffle`. */
  readonly id: string
  readonly directory: string
}

/**
 * Run one fixture against an adapter and diff the observation log.
 * Placeholder until T057; see `spec.md` CON-2.
 */
export function runFixture(_fixture: FixtureCase): never {
  throw new Error('fixture runner is not implemented yet (see tasks.md T057)')
}
