import { readFileSync } from 'node:fs'
import { fileURLToPath } from 'node:url'

import type { TargetScope } from '@sprout/core'

export interface PropertyDefinition {
  readonly unit: string
  readonly minimum: number
  readonly maximum: number
  readonly description: string
}

export interface FxTypeDefinition {
  readonly params: readonly string[]
  readonly requiredParams: readonly string[]
}

export interface PropertyVocabulary {
  readonly version: string
  readonly scopes: Readonly<
    Record<
      string,
      {
        readonly ownerIds: readonly string[]
        readonly properties: Readonly<Record<string, PropertyDefinition>>
      }
    >
  >
  readonly fxTypes: Readonly<Record<string, FxTypeDefinition>>
}

const propertiesPath = fileURLToPath(new URL('../../../schema/properties.json', import.meta.url))

let cached: PropertyVocabulary | undefined

/** Load the normative property vocabulary (spec.md §6.7). */
export function loadProperties(): PropertyVocabulary {
  cached ??= JSON.parse(readFileSync(propertiesPath, 'utf8')) as PropertyVocabulary
  return cached
}

/** The definition for a `(scope, property)` pair, or undefined when the pair is illegal. */
export function propertyFor(scope: TargetScope, name: string): PropertyDefinition | undefined {
  return loadProperties().scopes[scope]?.properties[name]
}
