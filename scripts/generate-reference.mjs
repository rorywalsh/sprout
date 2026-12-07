// Generates docs/property-reference.md from schema/properties.json so the parameter
// vocabulary has one source of truth (T062).
//
//   node scripts/generate-reference.mjs          # write
//   node scripts/generate-reference.mjs --check  # fail if the file is stale

import { readFileSync, writeFileSync } from 'node:fs'
import { dirname, join } from 'node:path'
import { fileURLToPath } from 'node:url'

const root = join(dirname(fileURLToPath(import.meta.url)), '..')
const source = JSON.parse(readFileSync(join(root, 'schema/properties.json'), 'utf8'))
const output = join(root, 'docs/property-reference.md')
const check = process.argv.includes('--check')

const cell = (value) => String(value).replace(/\|/g, '\\|')

const range = (property) => {
  if (property.minimum === undefined && property.maximum === undefined) return '—'
  return `${property.minimum ?? '−∞'}…${property.maximum ?? '∞'}`
}

const lines = [
  '# Property reference',
  '',
  '<!-- Generated from schema/properties.json by scripts/generate-reference.mjs. Do not edit. -->',
  '',
  `Schema version ${source.version}. A parameter may target a scope/property pair listed here, or a`,
  '`providerParam` declared by a provider manifest (PAR-15); the core validator rejects any other',
  'core property (`PROP-1`, `PROP-2`).',
  '',
  '## Parameter scopes',
  '',
]

for (const [scope, data] of Object.entries(source.scopes)) {
  lines.push(`### ${scope}`, '')
  lines.push('| Property | Unit | Range | Meaning |')
  lines.push('| :--- | :--- | :--- | :--- |')
  for (const [name, property] of Object.entries(data.properties)) {
    lines.push(
      `| \`${name}\` | ${cell(property.unit ?? '—')} | ${cell(range(property))} | ${cell(property.description)} |`,
    )
  }
  lines.push('')
}

lines.push('## FX types and parameters', '')
lines.push('| Type | Parameters | Required |')
lines.push('| :--- | :--- | :--- |')
for (const [type, data] of Object.entries(source.fxTypes)) {
  lines.push(
    `| \`${type}\` | ${data.params.map((name) => `\`${name}\``).join(', ')} | ${data.requiredParams.map((name) => `\`${name}\``).join(', ')} |`,
  )
}
lines.push('')
lines.push('FX parameter units and ranges come from the `fx` scope above.', '')
lines.push(
  'The standard FX profile is optional: a runtime may declare none, some or all of these types (`FX-7`).',
  '',
)

const rendered = lines.join('\n')

if (check) {
  let existing
  try {
    existing = readFileSync(output, 'utf8')
  } catch {
    console.error(`Missing ${output}. Run: pnpm docs:generate`)
    process.exit(1)
  }

  if (existing !== rendered) {
    console.error('docs/property-reference.md is stale. Run: pnpm docs:generate')
    process.exit(1)
  }

  console.log('property reference is up to date.')
} else {
  writeFileSync(output, rendered)
  console.log(`wrote ${output}`)
}
