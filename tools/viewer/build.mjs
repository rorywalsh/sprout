// Regenerates the data files the viewer loads, so it can be opened straight from disk
// (file://), where fetch() is blocked.
//
//   node tools/viewer/build.mjs           write the data files
//   node tools/viewer/build.mjs --check   fail if any is stale (used by CI)
import { readFileSync, writeFileSync } from 'node:fs'
import { fileURLToPath } from 'node:url'

const targets = [
  {
    source: 'schema/examples/showcase.bank.json',
    output: './showcase.js',
    global: 'SPROUT_BANK',
  },
  {
    source: 'schema/audio-bank.schema.json',
    output: './schema.js',
    global: 'SPROUT_SCHEMA',
  },
]

const check = process.argv.includes('--check')
let stale = 0

for (const target of targets) {
  const inputPath = fileURLToPath(new URL(`../../${target.source}`, import.meta.url))
  const outputPath = fileURLToPath(new URL(target.output, import.meta.url))
  const json = readFileSync(inputPath, 'utf8').trim()
  const generated = [
    `// Generated from ${target.source} by tools/viewer/build.mjs.`,
    '// Do not edit by hand; run `pnpm viewer` to refresh.',
    `window.${target.global} = ${json}`,
    '',
  ].join('\n')

  if (check) {
    let current = ''
    try {
      current = readFileSync(outputPath, 'utf8')
    } catch {
      current = ''
    }

    if (current !== generated) {
      console.error(`${target.output} is stale. Run \`pnpm viewer\` and commit the result.`)
      stale += 1
    }
  } else {
    writeFileSync(outputPath, generated)
    console.log(`Wrote ${outputPath}`)
  }
}

if (check) {
  if (stale > 0) process.exit(1)
  console.log('Viewer data files are up to date.')
} else {
  console.log('Open tools/viewer/index.html in a browser.')
}
