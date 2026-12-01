#!/usr/bin/env node
import { validate } from './index.js'

const usage = 'Usage: sprout-validate <bundle> [--json] [--lenient] [--strict-warnings]'

const args = process.argv.slice(2)
const flags = new Set(args.filter((argument) => argument.startsWith('--')))
const target = args.find((argument) => !argument.startsWith('--'))

if (target === undefined) {
  console.error(usage)
  process.exit(2)
}

const result = validate(target, { lenient: flags.has('--lenient') })

if (flags.has('--json')) {
  console.log(JSON.stringify(result, null, 2))
} else {
  console.log(`${target}: ${result.ok ? 'ok' : 'failed'}`)

  if (result.diagnostics.length === 0) {
    console.log('  no diagnostics')
  }

  for (const diagnostic of result.diagnostics) {
    console.log(
      `  ${diagnostic.severity} ${diagnostic.code} ${diagnostic.pointer || '/'}: ${diagnostic.message}`,
    )
    if (diagnostic.hint !== undefined) console.log(`        ${diagnostic.hint}`)
  }
}

const hasErrors = result.diagnostics.some((diagnostic) => diagnostic.severity === 'error')
const hasWarnings = result.diagnostics.some((diagnostic) => diagnostic.severity === 'warning')
const failed = hasErrors || (flags.has('--strict-warnings') && hasWarnings)

process.exit(failed ? 1 : 0)
