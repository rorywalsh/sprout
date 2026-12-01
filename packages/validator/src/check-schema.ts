// Structural check for every bank under schema/examples. This is the same check the
// test suite runs, exposed as a script so the exporter, CI and contributors share one path.
//
//   pnpm schema:check
import { readdirSync, readFileSync } from 'node:fs'
import { join } from 'node:path'
import { fileURLToPath } from 'node:url'

import { createBankValidator } from './schema.js'

const examplesDirectory = fileURLToPath(new URL('../../../schema/examples/', import.meta.url))
const files = readdirSync(examplesDirectory)
  .filter((name) => name.endsWith('.json'))
  .sort()

if (files.length === 0) {
  console.error('No examples found under schema/examples/.')
  process.exit(1)
}

const validate = createBankValidator()
let failures = 0

for (const file of files) {
  const bank = JSON.parse(readFileSync(join(examplesDirectory, file), 'utf8'))

  if (validate(bank)) {
    console.log(`ok  ${file}`)
    continue
  }

  failures += 1
  console.error(`FAIL ${file}`)
  for (const error of validate.errors ?? []) {
    console.error(`     ${error.instancePath || '/'} ${error.message ?? 'invalid'}`)
  }
}

if (failures > 0) {
  console.error(`\n${failures} of ${files.length} example(s) failed validation.`)
  process.exit(1)
}

console.log(`\n${files.length} example(s) valid.`)
