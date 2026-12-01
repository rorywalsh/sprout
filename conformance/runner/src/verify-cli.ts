import { verifyFixtures } from './verify.js'

const root = process.argv[2] ?? 'conformance/fixtures'
const { validations, failures } = verifyFixtures(root)

for (const validation of validations) {
  const detail = validation.codes.length === 0 ? '' : ` (${validation.codes.join(', ')})`
  const label = validation.expectedFailure ? 'expected' : 'ok'
  console.log(`${label.padEnd(8)} ${validation.id}${detail}`)
}

if (failures.length > 0) {
  console.error(`\n${failures.length} fixture problem(s):`)
  for (const failure of failures) console.error(`  ${failure}`)
  process.exit(1)
}

console.log(`\n${validations.length} fixture bundle(s) verified.`)
