import { readFileSync } from 'node:fs'
import { fileURLToPath } from 'node:url'

import type { ValidateFunction } from 'ajv'
import Ajv2020 from 'ajv/dist/2020.js'
import addFormats from 'ajv-formats'

/**
 * Path to the vendored v1 schema, resolved from this module in both `src/` and
 * `dist/` (both are one directory below `packages/validator`).
 */
const defaultSchemaPath = fileURLToPath(
  new URL('../../../schema/audio-bank.schema.json', import.meta.url),
)

/** Load the vendored bank schema from disk (spec.md VAL-5: no network access). */
export function loadBankSchema(): unknown {
  return JSON.parse(readFileSync(defaultSchemaPath, 'utf8'))
}

/**
 * Compile the bank schema under strict draft 2020-12 settings.
 *
 * `strictRequired` is off because `required` inside `if/then` deliberately refers to
 * properties declared on the enclosing schema; every other strict check stays on.
 */
export function createBankValidator(schema: unknown = loadBankSchema()): ValidateFunction {
  const ajv = new Ajv2020({ allErrors: true, strict: true, strictRequired: false })
  addFormats(ajv)
  return ajv.compile(schema as object)
}
