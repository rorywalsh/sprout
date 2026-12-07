// Structural check for provider and capability manifests under schema/examples.
// The same validators are used by the test suite; this script gives CI and
// contributors one command without rebuilding the rest of the toolchain.
//
//   pnpm manifests:check
import { readdirSync, readFileSync } from 'node:fs'
import { join } from 'node:path'
import { fileURLToPath } from 'node:url'

import type { ValidateFunction } from 'ajv'

import { createCapabilitiesValidator, createProviderValidator } from './schema.js'

const examplesDirectory = fileURLToPath(new URL('../../../schema/examples/', import.meta.url))
const providerDirectory = join(examplesDirectory, 'providers')
const capabilityDirectory = join(examplesDirectory, 'capabilities')

interface ManifestFile {
  readonly label: string
  readonly path: string
}

const providerFiles: ManifestFile[] = readdirSync(providerDirectory, { recursive: true })
  .map((name) => String(name))
  .filter((name) => name.endsWith('provider.json'))
  .sort()
  .map((name) => ({
    label: `providers/${name}`,
    path: join(providerDirectory, name),
  }))

const capabilityFiles: ManifestFile[] = readdirSync(capabilityDirectory)
  .filter((name) => name.endsWith('.json'))
  .sort()
  .map((name) => ({
    label: `capabilities/${name}`,
    path: join(capabilityDirectory, name),
  }))

function check(files: readonly ManifestFile[], validate: ValidateFunction): number {
  let failures = 0
  for (const file of files) {
    const manifest = JSON.parse(readFileSync(file.path, 'utf8'))
    if (validate(manifest)) {
      console.log(`ok  ${file.label}`)
      continue
    }

    failures += 1
    console.error(`FAIL ${file.label}`)
    for (const error of validate.errors ?? []) {
      console.error(`     ${error.instancePath || '/'} ${error.message ?? 'invalid'}`)
    }
  }
  return failures
}

if (providerFiles.length === 0 || capabilityFiles.length === 0) {
  console.error('No manifest examples found under schema/examples/.')
  process.exit(1)
}

let failures = 0
failures += check(providerFiles, createProviderValidator())
failures += check(capabilityFiles, createCapabilitiesValidator())

if (failures > 0) {
  console.error(`\n${failures} manifest example(s) failed validation.`)
  process.exit(1)
}

console.log(`\n${providerFiles.length + capabilityFiles.length} manifest example(s) valid.`)
