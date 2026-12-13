#!/usr/bin/env node
// Minimal JSON-lines conformance adapter used by the runner tests (T052).
// It replays the fixture's expected.json, so it proves the protocol plumbing rather than
// runtime behaviour. See conformance/PROTOCOL.md.
import { readFileSync } from 'node:fs'
import { join } from 'node:path'
import { createInterface } from 'node:readline'

const PROTOCOL_VERSION = 1

const send = (message) => {
  process.stdout.write(`${JSON.stringify(message)}\n`)
}

let expected = []

send({ type: 'ready', protocol: PROTOCOL_VERSION })

const lines = createInterface({ input: process.stdin })

lines.on('line', (line) => {
  if (line.trim() === '') return

  const command = JSON.parse(line)

  switch (command.type) {
    case 'load':
      expected = JSON.parse(readFileSync(join(command.bundle, 'expected.json'), 'utf8'))
      send({ type: 'ack', id: command.id })
      break

    case 'capabilities':
      send({ type: 'capabilities', id: command.id, codecs: ['wav'], standardFx: [], providers: [] })
      break

    case 'finish':
      for (const observation of expected) send({ type: 'observation', observation })
      send({ type: 'done', id: command.id })
      break

    default:
      send({ type: 'ack', id: command.id })
  }
})
