// Generates conformance/fixtures/invalid/<CODE>/ — one minimal bundle per diagnostic.
//
//   node conformance/validation/generate.mjs
//
// Each bundle is a small delta from a valid base bank, so the defect is easy to see.
// `case.json` records the expected code and severity for `pnpm fixtures:validate`.
// BANK_PATH_INVALID is the one code a full bundle cannot reach (the schema pattern
// rejects the path before the semantic check); it is covered by a direct unit test.

import { copyFileSync, mkdirSync, rmSync, writeFileSync } from 'node:fs'
import { dirname, join } from 'node:path'
import { fileURLToPath } from 'node:url'

const here = dirname(fileURLToPath(import.meta.url))
const fixtures = join(here, '..', 'fixtures')
const output = join(fixtures, 'invalid')

const copy = (source, target) => {
  mkdirSync(dirname(target), { recursive: true })
  copyFileSync(join(fixtures, source), target)
}

/** A valid 48 kHz PCN WAV with no samples; enough for the audio probe. */
const silentWav = () => {
  const buffer = Buffer.alloc(44)
  buffer.write('RIFF', 0, 'ascii')
  buffer.writeUInt32LE(36, 4)
  buffer.write('WAVE', 8, 'ascii')
  buffer.write('fmt ', 12, 'ascii')
  buffer.writeUInt32LE(16, 16)
  buffer.writeUInt16LE(1, 20)
  buffer.writeUInt16LE(1, 22)
  buffer.writeUInt32LE(48_000, 24)
  buffer.writeUInt32LE(96_000, 28)
  buffer.writeUInt16LE(2, 32)
  buffer.writeUInt16LE(16, 34)
  buffer.write('data', 36, 'ascii')
  buffer.writeUInt32LE(0, 40)
  return buffer
}

const action = (event = {}) => ({
  schemaVersion: '2.1.0',
  bankId: 'fixture_invalid',
  name: 'Invalid',
  events: [
    {
      id: 'evt',
      name: 'Event',
      type: 'action',
      layers: [{ id: 'lyr', audio: 'audio/tone.wav' }],
      ...event,
    },
  ],
})

const timeline = (event = {}) => ({
  schemaVersion: '2.1.0',
  bankId: 'fixture_invalid',
  name: 'Invalid',
  events: [
    {
      id: 'evt',
      name: 'Event',
      type: 'timeline',
      duration: 8,
      startSegmentId: 'a',
      segments: [
        { id: 'a', name: 'A', start: 0, end: 4, loop: false },
        { id: 'b', name: 'B', start: 4, end: 8, loop: false },
      ],
      layers: [{ id: 'lyr', startTime: 0, duration: 8, audio: 'audio/tone.wav' }],
      ...event,
    },
  ],
})

const parameter = (overrides = {}) => ({
  id: 'p',
  name: 'level',
  defaultValue: 0,
  min: -96,
  max: 24,
  target: { scope: 'layer', layerId: 'lyr', property: 'gainDb' },
  ...overrides,
})

const cases = []
const add = (code, options) => cases.push({ code, severity: 'error', ...options })

// Bundle loading.
add('BUNDLE_NOT_FOUND', { target: 'missing', bundle: false })
add('BUNDLE_NO_BANK', { bundle: false })
add('BUNDLE_UNREADABLE', { unreadable: true })
add('BUNDLE_INVALID_JSON', { rawBank: '{ "schemaVersion": ' })

// Structural schema errors (validation stops here).
add('SCHEMA_REQUIRED', {
  build: () => {
    const bank = action()
    delete bank.name
    return bank
  },
})
add('SCHEMA_UNKNOWN_PROPERTY', { build: () => ({ ...action(), extra: true }) })
add('SCHEMA_ENUM', { build: () => action({ type: 'bogus' }) })
add('SCHEMA_TYPE', { build: () => ({ ...action(), name: 42 }) })
add('SCHEMA_PATTERN', { build: () => action({ id: 'Bad Id' }) })
add('SCHEMA_MIN_ITEMS', { build: () => ({ ...action(), events: [] }) })
add('SCHEMA_RANGE', { build: () => action({ maxVoices: 0 }) })
add('SCHEMA_INVALID', {
  build: () =>
    action({
      layers: [
        {
          id: 'lyr',
          audio: 'audio/tone.wav',
          playlist: { mode: 'random', items: [{ id: 'a', audio: 'audio/tone.wav' }] },
        },
      ],
    }),
})

// Path and audio checks.
add('BANK_PATH_ESCAPE', {
  build: () => action({ layers: [{ id: 'lyr', audio: '../escape.wav' }] }),
})
add('BANK_AUDIO_MISSING', {
  build: () => action({ layers: [{ id: 'lyr', audio: 'audio/does-not-exist.wav' }] }),
})
add('AUDIO_UNREADABLE', {
  build: () => action({ layers: [{ id: 'lyr', audio: 'audio/bad.bin' }] }),
  files: { 'audio/bad.bin': Buffer.from('bad') },
})
add('AUDIO_CONTAINER_MISMATCH', {
  build: () => action({ layers: [{ id: 'lyr', audio: 'audio/ogg_as_wav.wav' }] }),
  copy: [['container-mismatch/audio/ogg_as_wav.wav', 'audio/ogg_as_wav.wav']],
})
add('AUDIO_UNSUPPORTED_CODEC', {
  build: () => action({ layers: [{ id: 'lyr', audio: 'audio/tone_aac.m4a' }] }),
  copy: [['unsupported-codec/audio/tone_aac.m4a', 'audio/tone_aac.m4a']],
})
add('AUDIO_INVALID_FORMAT', {
  build: () => action({ layers: [{ id: 'lyr', audio: 'audio/tone_44100.wav' }] }),
  copy: [['bad-wav/audio/tone_44100.wav', 'audio/tone_44100.wav']],
})
add('AUDIO_GAPLESS_UNSAFE', {
  severity: 'warning',
  build: () =>
    timeline({
      segments: [
        { id: 'a', name: 'A', start: 0, end: 4, loop: true },
        { id: 'b', name: 'B', start: 4, end: 8, loop: false },
      ],
      layers: [{ id: 'lyr', startTime: 0, duration: 8, audio: 'audio/tone_padded.mp3' }],
    }),
  copy: [['gapless-mp3/audio/tone_padded.mp3', 'audio/tone_padded.mp3']],
})

// Identity.
add('BANK_DUPLICATE_EVENT_ID', {
  build: () => {
    const bank = action()
    bank.events.push(structuredClone(bank.events[0]))
    return bank
  },
})
add('EVT_DUPLICATE_LAYER_ID', {
  build: () =>
    action({
      layers: [
        { id: 'lyr', audio: 'audio/tone.wav' },
        { id: 'lyr', audio: 'audio/tone.wav' },
      ],
    }),
})
add('EVT_DUPLICATE_GROUP_ID', {
  build: () =>
    action({
      groups: [
        { id: 'g', name: 'G1' },
        { id: 'g', name: 'G2' },
      ],
      layers: [{ id: 'lyr', audio: 'audio/tone.wav', groupId: 'g' }],
    }),
})
add('EVT_DUPLICATE_FX_ID', {
  build: () =>
    action({
      fx: [
        { id: 'f', type: 'gain', params: { gainDb: 0 } },
        { id: 'f', type: 'gain', params: { gainDb: 0 } },
      ],
    }),
})
add('EVT_DUPLICATE_ITEM_ID', {
  build: () =>
    action({
      layers: [
        {
          id: 'lyr',
          playlist: {
            mode: 'random',
            items: [
              { id: 'a', audio: 'audio/tone.wav' },
              { id: 'a', audio: 'audio/tone.wav' },
            ],
          },
        },
      ],
    }),
})
add('SEG_DUPLICATE_ID', {
  build: () =>
    timeline({
      segments: [
        { id: 'a', name: 'A', start: 0, end: 4, loop: false },
        { id: 'a', name: 'A2', start: 4, end: 8, loop: false },
      ],
    }),
})

// Parameters.
add('PAR_DUPLICATE_ID', {
  build: () => action({ parameters: [parameter(), parameter({ name: 'other' })] }),
})
add('PAR_DUPLICATE_NAME', {
  build: () => action({ parameters: [parameter(), parameter({ id: 'p2' })] }),
})
add('PAR_DUPLICATE_TARGET', {
  build: () => action({ parameters: [parameter(), parameter({ id: 'p2', name: 'other' })] }),
})
add('PAR_RANGE', {
  build: () => action({ parameters: [parameter({ min: 1, max: 1, defaultValue: 1 })] }),
})
add('PAR_DEFAULT_RANGE', {
  build: () => action({ parameters: [parameter({ min: 0, max: 1, defaultValue: 2 })] }),
})
add('PAR_UNKNOWN_LAYER', {
  build: () =>
    action({
      parameters: [parameter({ target: { scope: 'layer', layerId: 'ghost', property: 'gainDb' } })],
    }),
})
add('PAR_UNKNOWN_GROUP', {
  build: () =>
    action({
      parameters: [parameter({ target: { scope: 'group', groupId: 'ghost', property: 'gainDb' } })],
    }),
})
add('PAR_UNKNOWN_FX', {
  build: () =>
    action({
      groups: [{ id: 'g', name: 'G', fx: [{ id: 'f', type: 'gain', params: { gainDb: 0 } }] }],
      layers: [{ id: 'lyr', audio: 'audio/tone.wav', groupId: 'g' }],
      parameters: [
        parameter({ target: { scope: 'fx', groupId: 'g', fxId: 'ghost', property: 'gainDb' } }),
      ],
    }),
})
add('PAR_UNKNOWN_PROPERTY', {
  build: () =>
    action({ parameters: [parameter({ target: { scope: 'event', property: 'cutoffHz' } })] }),
})
add('FX_UNKNOWN_PARAM', {
  build: () =>
    action({
      fx: [{ id: 'f', type: 'lowpass', params: { cutoffHz: 1000 } }],
      parameters: [
        parameter({
          target: { scope: 'fx', groupId: 'master', fxId: 'f', property: 'thresholdDb' },
        }),
      ],
    }),
})
add('LAY_UNKNOWN_GROUP', {
  build: () => action({ layers: [{ id: 'lyr', audio: 'audio/tone.wav', groupId: 'ghost' }] }),
})

// Variation groups.
add('PLA_GROUP_NO_SELECTOR', {
  build: () =>
    action({
      layers: [
        {
          id: 'lyr',
          playlist: {
            mode: 'shuffle',
            items: [
              { id: 'a', audio: 'audio/tone.wav', group: 'gravel' },
              { id: 'b', audio: 'audio/tone.wav', group: 'concrete' },
            ],
          },
        },
      ],
    }),
})
add('PLA_UNKNOWN_DEFAULT_GROUP', {
  build: () =>
    action({
      layers: [
        {
          id: 'lyr',
          playlist: {
            mode: 'shuffle',
            selector: 'surface',
            defaultGroup: 'wood',
            items: [{ id: 'a', audio: 'audio/tone.wav', group: 'gravel' }],
          },
        },
      ],
    }),
})

// Segments.
add('SEG_UNKNOWN_START', { build: () => timeline({ startSegmentId: 'ghost' }) })
add('SEG_EMPTY', {
  build: () => timeline({ segments: [{ id: 'a', name: 'A', start: 4, end: 4, loop: false }] }),
})
add('SEG_OUT_OF_RANGE', {
  build: () => timeline({ segments: [{ id: 'a', name: 'A', start: 0, end: 10, loop: false }] }),
})
add('SEG_UNORDERED', {
  build: () =>
    timeline({
      segments: [
        { id: 'b', name: 'B', start: 4, end: 8, loop: false },
        { id: 'a', name: 'A', start: 0, end: 2, loop: false },
      ],
    }),
})
add('SEG_OVERLAP', {
  build: () =>
    timeline({
      segments: [
        { id: 'a', name: 'A', start: 0, end: 4, loop: false },
        { id: 'b', name: 'B', start: 3, end: 8, loop: false },
      ],
    }),
})

// Envelopes.
add('ENV_NOT_MONOTONIC', {
  build: () =>
    action({
      parameters: [
        parameter({
          envelope: {
            enabled: true,
            domain: 'timeline_seconds',
            points: [
              { x: 0, value: 0 },
              { x: 0, value: 1 },
            ],
          },
        }),
      ],
    }),
})
add('ENV_X_RANGE', {
  build: () =>
    action({
      parameters: [
        parameter({
          envelope: {
            enabled: true,
            domain: 'timeline_normalized',
            points: [
              { x: 0, value: 0 },
              { x: 2, value: 1 },
            ],
          },
        }),
      ],
    }),
})

// Warnings that need probed audio durations (T090).
add('LAY_DURATION_TRUNCATED', {
  severity: 'warning',
  build: () =>
    action({
      layers: [{ id: 'lyr', startTime: 0, duration: 0.5, audio: 'audio/tone.ogg' }],
    }),
  copy: [['scatter-seed/audio/tone.ogg', 'audio/tone.ogg']],
})
add('PLA_CONCURRENT_UNEQUAL', {
  severity: 'warning',
  build: () =>
    action({
      layers: [
        {
          id: 'lyr',
          playlist: {
            mode: 'concurrent',
            items: [
              { id: 'short', audio: 'audio/short.wav' },
              { id: 'long', audio: 'audio/long.ogg' },
            ],
          },
        },
      ],
    }),
  copy: [
    ['action-shuffle/audio/tone.wav', 'audio/short.wav'],
    ['scatter-seed/audio/tone.ogg', 'audio/long.ogg'],
  ],
})

// Warnings (validation still succeeds).
add('PAR_NO_TARGET', {
  severity: 'warning',
  build: () => action({ parameters: [parameter({ target: undefined })] }),
})
add('PAR_BANK_TARGET_AMBIGUOUS', {
  severity: 'warning',
  build: () => ({ ...action(), parameters: [parameter()] }),
})
add('GRP_UNUSED', {
  severity: 'warning',
  build: () => action({ groups: [{ id: 'g', name: 'Unused' }] }),
})
add('PAR_SPAWN_RATE_NOT_SCATTER', {
  severity: 'warning',
  build: () =>
    action({
      parameters: [
        parameter({ target: { scope: 'layer', layerId: 'lyr', property: 'spawnRate' } }),
      ],
    }),
})
add('ENV_EXP_NONPOSITIVE', {
  severity: 'warning',
  build: () =>
    action({
      parameters: [
        parameter({
          envelope: {
            enabled: true,
            domain: 'timeline_seconds',
            points: [
              { x: 0, value: 0, curve: 'exp' },
              { x: 1, value: 1 },
            ],
          },
        }),
      ],
    }),
})

rmSync(output, { recursive: true, force: true })
mkdirSync(output, { recursive: true })

for (const entry of cases) {
  const directory = join(output, entry.code)
  mkdirSync(directory, { recursive: true })

  const record = { code: entry.code, severity: entry.severity }
  if (entry.target !== undefined) record.target = entry.target
  writeFileSync(join(directory, 'case.json'), `${JSON.stringify(record, null, 2)}\n`)

  if (entry.rawBank !== undefined) {
    writeFileSync(join(directory, 'bank.json'), entry.rawBank)
    continue
  }

  if (entry.unreadable === true) {
    mkdirSync(join(directory, 'bank.json'), { recursive: true })
    writeFileSync(
      join(directory, 'bank.json', '.gitkeep'),
      'This directory is intentionally named bank.json so readFileSync fails with EISDIR.\n',
    )
    continue
  }

  if (entry.bundle === false) continue

  writeFileSync(join(directory, 'bank.json'), `${JSON.stringify(entry.build(), null, 2)}\n`)

  if (entry.files !== undefined) {
    for (const [name, contents] of Object.entries(entry.files)) {
      mkdirSync(dirname(join(directory, name)), { recursive: true })
      writeFileSync(join(directory, name), contents)
    }
  }

  for (const [source, target] of entry.copy ?? []) copy(source, join(directory, target))

  if ((entry.copy ?? []).length === 0 && entry.files === undefined) {
    mkdirSync(join(directory, 'audio'), { recursive: true })
    writeFileSync(join(directory, 'audio', 'tone.wav'), silentWav())
  }
}

console.log(`wrote ${cases.length} invalid fixture(s) to ${output}`)
