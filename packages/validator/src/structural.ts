import { escapeJsonPointerSegment } from '@sprout/core'
import type { Diagnostic } from '@sprout/core'
import type { ErrorObject, ValidateFunction } from 'ajv'

import { createBankValidator } from './schema.js'

let compiled: ValidateFunction | undefined

const validator = (): ValidateFunction => (compiled ??= createBankValidator())

/** Stable diagnostic codes for structural failures (spec.md VAL-2). */
const codeFor = (keyword: string): string => {
  switch (keyword) {
    case 'required':
      return 'SCHEMA_REQUIRED'
    case 'additionalProperties':
      return 'SCHEMA_UNKNOWN_PROPERTY'
    case 'enum':
      return 'SCHEMA_ENUM'
    case 'type':
      return 'SCHEMA_TYPE'
    case 'pattern':
      return 'SCHEMA_PATTERN'
    case 'minItems':
      return 'SCHEMA_MIN_ITEMS'
    case 'minimum':
    case 'maximum':
    case 'exclusiveMinimum':
    case 'exclusiveMaximum':
      return 'SCHEMA_RANGE'
    default:
      return 'SCHEMA_INVALID'
  }
}

const messageFor = (error: ErrorObject): string => {
  switch (error.keyword) {
    case 'required':
      return `Missing required property "${error.params.missingProperty}".`
    case 'additionalProperties':
      return `Unknown property "${error.params.additionalProperty}".`
    case 'enum':
      return `Must be one of: ${(error.params.allowedValues as unknown[]).join(', ')}.`
    case 'type':
      return `Must be ${error.params.type as string}.`
    case 'minItems':
      return `Must contain at least ${error.params.limit as number} item(s).`
    case 'pattern':
      return `Does not match the pattern ${error.params.pattern as string}.`
    case 'minimum':
      return `Must be at least ${error.params.limit as number}.`
    case 'maximum':
      return `Must be at most ${error.params.limit as number}.`
    case 'exclusiveMinimum':
      return `Must be greater than ${error.params.limit as number}.`
    case 'exclusiveMaximum':
      return `Must be less than ${error.params.limit as number}.`
    default:
      return error.message ?? 'Invalid value.'
  }
}

const hintFor = (error: ErrorObject): string | undefined => {
  if (error.keyword === 'additionalProperties') {
    return 'Remove it, or move it under its `extensions` object (spec.md EXT-1).'
  }
  if (error.keyword === 'required') {
    return 'See spec.md §6 for the required shape of this object.'
  }
  return undefined
}

const pointerFor = (error: ErrorObject): string => {
  if (error.keyword !== 'additionalProperties') return error.instancePath
  const property = String(error.params.additionalProperty)
  return `${error.instancePath}/${escapeJsonPointerSegment(property)}`
}

export interface StructuralOptions {
  /**
   * Ignore unknown-property failures (spec.md BANK-7). Used by `--lenient` for adapter
   * debugging; extra fields are still reported in strict mode, which is the default.
   */
  readonly lenient?: boolean
}

/** Validate the bank document against the vendored schema. */
export function validateStructure(
  document: unknown,
  options: StructuralOptions = {},
): Diagnostic[] {
  const validate = validator()
  if (validate(document)) return []

  const diagnostics: Diagnostic[] = []

  for (const error of validate.errors ?? []) {
    if (options.lenient === true && error.keyword === 'additionalProperties') continue

    const hint = hintFor(error)

    diagnostics.push({
      code: codeFor(error.keyword),
      severity: 'error',
      pointer: pointerFor(error),
      message: messageFor(error),
      ...(hint === undefined ? {} : { hint }),
    })
  }

  return diagnostics
}
