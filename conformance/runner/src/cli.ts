import { existsSync, readdirSync, statSync } from 'node:fs'
import { join } from 'node:path'

import { runFixture } from './index.js'

const args = process.argv.slice(2)
const update = args.includes('--update')
const root = args.find((argument) => !argument.startsWith('--')) ?? 'conformance/fixtures'

let count = 0
let failures = 0

for (const entry of readdirSync(root)) {
  const directory = join(root, entry)
  if (!statSync(directory).isDirectory()) continue
  if (!existsSync(join(directory, 'script.json'))) continue

  count += 1

  try {
    const result = runFixture(directory, { update })

    if (result.ok) {
      console.log(`ok   ${result.id} (${result.actual.length} observation(s))`)
      continue
    }

    failures += 1
    console.error(`FAIL ${result.id}`)
    for (const line of result.differences) console.error(`     ${line}`)
  } catch (error) {
    failures += 1
    console.error(`ERROR ${entry}: ${(error as Error).message}`)
  }
}

if (count === 0) {
  console.error(`No fixtures with script.json under ${root}.`)
  process.exit(1)
}

console.log(`\n${count - failures}/${count} fixture(s) passed.`)
process.exit(failures > 0 ? 1 : 0)
