import { existsSync, readdirSync, statSync } from 'node:fs'
import { basename, join } from 'node:path'

import type { CapabilityProfile } from './adapter.js'
import { createJsonLinesAdapter } from './jsonl.js'
import { runFixture } from './index.js'
import { loadProfile } from './profile.js'

const usage = `Usage: sprout-conformance [fixtures] [--update] [--adapter <command>] [--profile <file>]

  fixtures           Directory of fixture cases (default: conformance/fixtures)
  --update           Regenerate expected.json from the reference runtime
  --adapter <cmd>    Run every fixture against an external JSON-lines adapter
  --profile <file>   Run only the fixtures covered by a capability profile`

const args = process.argv.slice(2)
let update = false
let root = 'conformance/fixtures'
let adapterCommand: string | undefined
let profile: CapabilityProfile | undefined

for (let index = 0; index < args.length; index += 1) {
  const argument = args[index]!

  if (argument === '--update') {
    update = true
  } else if (argument === '--adapter') {
    adapterCommand = args[index + 1]
    if (adapterCommand === undefined) {
      console.error('--adapter needs a command.\n')
      console.error(usage)
      process.exit(2)
    }
    index += 1
  } else if (argument === '--profile') {
    const path = args[index + 1]
    if (path === undefined) {
      console.error('--profile needs a capabilities JSON file.\n')
      console.error(usage)
      process.exit(2)
    }
    profile = loadProfile(path)
    index += 1
  } else if (argument === '--help' || argument === '-h') {
    console.log(usage)
    process.exit(0)
  } else if (argument.startsWith('--')) {
    console.error(`Unknown option ${argument}.\n`)
    console.error(usage)
    process.exit(2)
  } else {
    root = argument
  }
}

if (update && adapterCommand !== undefined) {
  console.error(
    '--update regenerates from the reference runtime and cannot be combined with --adapter.',
  )
  process.exit(2)
}

const adapter =
  adapterCommand === undefined
    ? undefined
    : () => createJsonLinesAdapter({ command: adapterCommand })

let count = 0
let failures = 0

const isFixture = (directory: string): boolean =>
  existsSync(join(directory, 'script.json')) && statSync(directory).isDirectory()

const directories = isFixture(root)
  ? [root]
  : readdirSync(root)
      .map((entry) => join(root, entry))
      .filter((directory) => statSync(directory).isDirectory() && isFixture(directory))

for (const directory of directories) {
  count += 1

  try {
    const result = await runFixture(directory, {
      update,
      ...(adapter === undefined ? {} : { adapter }),
      ...(profile === undefined ? {} : { profile }),
    })

    if (result.skipped === true) {
      console.log(`skip ${result.id} (${result.reason ?? 'not covered by profile'})`)
      continue
    }

    if (result.ok) {
      console.log(`ok   ${result.id} (${result.actual.length} observation(s))`)
      continue
    }

    failures += 1
    console.error(`FAIL ${result.id}`)
    if (result.error !== undefined) console.error(`     ${result.error}`)
    for (const line of result.differences) console.error(`     ${line}`)
  } catch (error) {
    failures += 1
    console.error(`ERROR ${basename(directory)}: ${(error as Error).message}`)
  }
}

if (count === 0) {
  console.error(`No fixtures with script.json under ${root}.`)
  process.exit(1)
}

if (failures > 0) {
  console.error(`\n${failures} of ${count} fixture(s) failed.`)
  process.exit(1)
}

console.log(`\n${count}/${count} fixture(s) passed.`)
