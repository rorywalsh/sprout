import { mkdtemp, readFile, rm } from 'node:fs/promises'
import { tmpdir } from 'node:os'
import { basename, join, resolve } from 'node:path'

import { generateFixtures } from './index.js'

const usage = `Usage: sprout-make-fixtures <out-dir> [--check]

  <out-dir>   Directory to write <name>.wav and <name>.ogg into
  --check     Generate into a temporary directory and verify <out-dir> is byte-identical`

const args = process.argv.slice(2)
let outDir: string | undefined
let check = false

for (const argument of args) {
  if (argument === '--check') {
    check = true
  } else if (argument === '--help' || argument === '-h') {
    console.log(usage)
    process.exit(0)
  } else if (argument.startsWith('--')) {
    console.error(`Unknown option ${argument}.\n`)
    console.error(usage)
    process.exit(2)
  } else if (outDir === undefined) {
    outDir = argument
  } else {
    console.error(`Unexpected argument ${argument}.\n`)
    console.error(usage)
    process.exit(2)
  }
}

if (outDir === undefined) {
  console.error(usage)
  process.exit(2)
}

const target = resolve(outDir)

if (!check) {
  const files = await generateFixtures(target)
  for (const file of files) console.log(`${file.path} (${file.bytes} bytes)`)
  console.log(`\n${files.length} file(s) written.`)
} else {
  const temporary = await mkdtemp(join(tmpdir(), 'sprout-fixtures-'))

  try {
    const files = await generateFixtures(temporary)
    let failures = 0

    for (const file of files) {
      const name = basename(file.path)
      let existing: Buffer

      try {
        existing = await readFile(join(target, name))
      } catch {
        failures += 1
        console.error(`missing ${name}`)
        continue
      }

      const fresh = await readFile(file.path)
      if (!existing.equals(fresh)) {
        failures += 1
        console.error(`differs ${name}`)
      }
    }

    if (failures > 0) {
      console.error(`\n${failures} of ${files.length} file(s) do not match ${target}.`)
      process.exit(1)
    }

    console.log(`${files.length} file(s) match ${target}.`)
  } finally {
    await rm(temporary, { recursive: true, force: true })
  }
}
