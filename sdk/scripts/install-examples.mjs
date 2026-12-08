// Package and install the SDK example providers into the per-user Sprout
// provider registry. Run after building the SDK:
//
//   cmake -S sdk -B build/sdk
//   cmake --build build/sdk --config Release
//   node sdk/scripts/install-examples.mjs
//
// Use --destination <dir> to install somewhere else (for example a project
// registry scanned through SPROUT_PROVIDER_PATH).

import { createHash } from 'node:crypto'
import { copyFileSync, existsSync, mkdirSync, readFileSync, writeFileSync } from 'node:fs'
import { homedir } from 'node:os'
import { dirname, join, resolve } from 'node:path'
import { fileURLToPath } from 'node:url'

const root = resolve(dirname(fileURLToPath(import.meta.url)), '../..')
const args = process.argv.slice(2)
const destinationIndex = args.indexOf('--destination')
const explicitDestination = destinationIndex >= 0 ? args[destinationIndex + 1] : undefined

const platform =
  process.platform === 'win32'
    ? process.arch === 'arm64'
      ? 'win-arm64'
      : 'win-x64'
    : process.platform === 'darwin'
      ? process.arch === 'arm64'
        ? 'mac-arm64'
        : 'mac-x64'
      : process.arch === 'arm64'
        ? 'linux-arm64'
        : 'linux-x64'

const extension =
  process.platform === 'win32' ? '.dll' : process.platform === 'darwin' ? '.dylib' : '.so'
const prefix = process.platform === 'win32' ? '' : 'lib'

const destination =
  explicitDestination ??
  (process.platform === 'win32'
    ? join(process.env.APPDATA ?? homedir(), 'Sprout', 'providers')
    : process.platform === 'darwin'
      ? join(homedir(), 'Library', 'Application Support', 'Sprout', 'providers')
      : join(
          process.env.XDG_DATA_HOME ?? join(homedir(), '.local', 'share'),
          'sprout',
          'providers',
        ))

const binaryDirectories = [
  join(root, 'build', 'sdk', 'bin', 'Release'),
  join(root, 'build', 'sdk', 'bin', 'RelWithDebInfo'),
  join(root, 'build', 'sdk', 'bin'),
]

const providers = [
  {
    packageName: 'sprout-example-gain',
    binary: 'sprout_gain_effect',
    manifest: {
      schemaVersion: '1.0.0',
      id: 'sprout.example.gain',
      name: 'Example Gain',
      kind: 'effect',
      version: '1.0.0',
      abiVersion: 1,
      description: 'SDK example stereo gain with parameter smoothing.',
      channels: { in: 2, out: 2 },
      parameters: [{ id: 'gain', label: 'Gain', default: 0.5 }],
      latencySamples: 0,
      tailSeconds: 0,
    },
  },
  {
    packageName: 'sprout-example-multi-filter',
    binary: 'sprout_multi_filter',
    manifest: {
      schemaVersion: '1.0.0',
      id: 'sprout.example.multi_filter',
      name: 'Example Multi Filter',
      kind: 'effect',
      version: '1.0.0',
      abiVersion: 1,
      description: 'SDK example two-stage high-pass and low-pass filter.',
      channels: { in: 2, out: 2 },
      parameters: [
        { id: 'lowCut', label: 'Low Cut', default: 0.0 },
        { id: 'lowQ', label: 'Low Q', default: 0.1 },
        { id: 'highCut', label: 'High Cut', default: 0.8 },
        { id: 'highQ', label: 'High Q', default: 0.1 },
      ],
      latencySamples: 0,
      tailSeconds: 0,
    },
  },
  {
    packageName: 'sprout-example-donkey',
    binary: 'sprout_donkey_source',
    manifest: {
      schemaVersion: '1.0.0',
      id: 'sprout.example.donkey',
      name: 'Example Donkey Source',
      kind: 'source',
      version: '1.0.0',
      abiVersion: 1,
      description: 'SDK example one-shot procedural donkey-call source.',
      channels: { in: 0, out: 2 },
      parameters: [
        { id: 'pitch', label: 'Pitch', default: 0.5 },
        { id: 'rasp', label: 'Rasp', default: 0.5 },
      ],
      latencySamples: 0,
      tailSeconds: 0.9,
    },
  },
]

function findBinary(name) {
  const filename = `${prefix}${name}${extension}`
  for (const directory of binaryDirectories) {
    const candidate = join(directory, filename)
    if (existsSync(candidate)) return candidate
  }
  throw new Error(`Could not find ${filename}. Build the SDK first.`)
}

mkdirSync(destination, { recursive: true })

for (const provider of providers) {
  const sourceBinary = findBinary(provider.binary)
  const packageDirectory = join(destination, provider.packageName)
  const binaryRelative = `lib/${platform}/${prefix}${provider.binary}${extension}`
  const binaryTarget = join(packageDirectory, binaryRelative)

  mkdirSync(dirname(binaryTarget), { recursive: true })
  copyFileSync(sourceBinary, binaryTarget)

  const hash = `sha256:${createHash('sha256').update(readFileSync(binaryTarget)).digest('hex')}`
  const manifest = {
    ...provider.manifest,
    binaries: [{ platform, path: binaryRelative, hash }],
  }

  writeFileSync(join(packageDirectory, 'provider.json'), `${JSON.stringify(manifest, null, 2)}\n`)
  console.log(`installed ${manifest.id} -> ${packageDirectory}`)
}

console.log(`\n${providers.length} example provider(s) installed in ${destination}`)
