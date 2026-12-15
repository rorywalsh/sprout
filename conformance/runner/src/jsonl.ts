import { spawn } from 'node:child_process'
import type { ChildProcessWithoutNullStreams } from 'node:child_process'
import { createInterface } from 'node:readline'
import type { Interface as ReadLineInterface } from 'node:readline'

import type { Bank } from '@sprout/core'
import type { Observation } from '@sprout/player'

import type { AdapterCapabilities, AdapterLoadOptions, BankAdapter } from './adapter.js'
import { PROTOCOL_VERSION, parseAdapterMessage } from './protocol.js'
import type { AdapterCapabilitiesMessage, AdapterCommand, AdapterMessage } from './protocol.js'

export interface JsonLinesAdapterOptions {
  /** Shell command that starts the adapter. The runner talks to it over stdin/stdout. */
  readonly command: string
  /** Working directory for the adapter process. Defaults to the runner's working directory. */
  readonly cwd?: string
  /** Per-command timeout in milliseconds. Defaults to 30 seconds. */
  readonly timeoutMs?: number
  /** Extra environment variables for the adapter process. */
  readonly env?: NodeJS.ProcessEnv
}

type CommandInput = AdapterCommand extends infer Command
  ? Command extends AdapterCommand
    ? Omit<Command, 'id'>
    : never
  : never

interface PendingRequest {
  readonly resolve: (value: AdapterCapabilities | undefined) => void
  readonly reject: (error: Error) => void
  readonly timer: NodeJS.Timeout
}

const DEFAULT_TIMEOUT_MS = 30_000

/**
 * A `BankAdapter` backed by a separate process speaking JSON-lines (plan.md §7.1).
 *
 * The adapter writes `{"type":"ready","protocol":1}` on start, then answers each command
 * with `ack`/`capabilities`/`done` after emitting any observations it produced. See
 * `conformance/PROTOCOL.md` for the full message reference.
 */
export function createJsonLinesAdapter(options: JsonLinesAdapterOptions): BankAdapter {
  return new JsonLinesAdapter(options)
}

class JsonLinesAdapter implements BankAdapter {
  private readonly child: ChildProcessWithoutNullStreams
  private readonly lines: ReadLineInterface
  private readonly pending = new Map<number, PendingRequest>()
  private readonly observations: Observation[] = []
  private readonly stderr: string[] = []
  private readonly timeoutMs: number
  private nextId = 1
  private exited: Error | undefined
  private ready: Promise<void>
  private resolveReady!: () => void
  private rejectReady!: (error: Error) => void

  constructor(options: JsonLinesAdapterOptions) {
    this.timeoutMs = options.timeoutMs ?? DEFAULT_TIMEOUT_MS
    this.child = spawn(options.command, {
      ...(options.cwd === undefined ? {} : { cwd: options.cwd }),
      env: options.env === undefined ? process.env : { ...process.env, ...options.env },
      shell: true,
      stdio: 'pipe',
    })

    this.lines = createInterface({ input: this.child.stdout })
    this.lines.on('line', (line) => this.receive(line))

    this.child.stderr.setEncoding('utf8')
    this.child.stderr.on('data', (chunk: string) => {
      this.stderr.push(chunk)
      if (this.stderr.join('').length > 8_000) this.stderr.shift()
    })

    this.ready = new Promise<void>((resolve, reject) => {
      this.resolveReady = resolve
      this.rejectReady = reject
    })
    // Suppress an unhandled rejection if the process dies before load() awaits it.
    this.ready.catch(() => undefined)

    this.child.on('error', (error) =>
      this.fail(new Error(`Adapter failed to start: ${error.message}`)),
    )
    this.child.on('exit', (code, signal) => {
      const detail = this.stderr.join('').trim()
      const reason =
        detail === ''
          ? `Adapter exited (code ${code ?? 'null'}, signal ${signal ?? 'none'}).`
          : `Adapter exited (code ${code ?? 'null'}, signal ${signal ?? 'none'}): ${detail}`
      this.fail(new Error(reason))
    })
  }

  async load(bank: Bank, options: AdapterLoadOptions): Promise<void> {
    await this.ready
    await this.send({
      type: 'load',
      bundle: options.bundle,
      bank,
      seed: options.seed,
      ...(options.profile === undefined ? {} : { profile: options.profile }),
    })
  }

  async trigger(
    eventId: string,
    at: number,
    selectors?: Readonly<Record<string, string>>,
  ): Promise<void> {
    await this.send({
      type: 'trigger',
      event: eventId,
      at,
      ...(selectors === undefined ? {} : { selectors }),
    })
  }

  async startTimeline(eventId: string, at: number, instanceId: string): Promise<void> {
    await this.send({ type: 'start', event: eventId, instance: instanceId, at })
  }

  async stop(instanceId: string, at: number): Promise<void> {
    await this.send({ type: 'stop', instance: instanceId, at })
  }

  async gotoSegment(
    instanceId: string,
    segmentId: string,
    at: number,
    options: { readonly crossfadeSec?: number } = {},
  ): Promise<void> {
    await this.send({
      type: 'jump',
      instance: instanceId,
      segment: segmentId,
      at,
      ...(options.crossfadeSec === undefined ? {} : { crossfadeSec: options.crossfadeSec }),
    })
  }

  async setParameter(name: string, value: number, at: number): Promise<void> {
    await this.send({ type: 'parameter', name, value, at })
  }

  async advance(to: number): Promise<void> {
    await this.send({ type: 'advance', at: to })
  }

  async capabilities(): Promise<AdapterCapabilities> {
    const result = (await this.send({ type: 'capabilities' })) as
      AdapterCapabilitiesMessage | undefined
    if (result === undefined || !Array.isArray(result.codecs)) {
      throw new Error('Adapter returned an invalid capabilities reply.')
    }
    const standardFx = Array.isArray(result.standardFx)
      ? result.standardFx
      : Array.isArray((result as { fxTypes?: unknown }).fxTypes)
        ? ((result as { fxTypes?: string[] }).fxTypes ?? [])
        : []
    const providers = Array.isArray(result.providers) ? result.providers : []
    return { codecs: result.codecs, standardFx, providers }
  }

  async takeLog(): Promise<Observation[]> {
    await this.send({ type: 'finish' })
    this.child.stdin.end()
    return [...this.observations]
  }

  private async send(command: CommandInput): Promise<AdapterCapabilities | undefined> {
    await this.ready
    if (this.exited !== undefined) throw this.exited

    const id = this.nextId
    this.nextId += 1

    return new Promise<AdapterCapabilities | undefined>((resolve, reject) => {
      const timer = setTimeout(() => {
        this.pending.delete(id)
        reject(new Error(`Adapter timed out after ${this.timeoutMs}ms on "${command.type}".`))
      }, this.timeoutMs)

      this.pending.set(id, { resolve, reject, timer })
      this.child.stdin.write(`${JSON.stringify({ ...command, id })}\n`)
    })
  }

  private receive(line: string): void {
    let message: AdapterMessage
    try {
      message = parseAdapterMessage(line)
    } catch (error) {
      this.fail(new Error(`Invalid protocol line: ${(error as Error).message}`))
      return
    }

    switch (message.type) {
      case 'ready':
        if (message.protocol !== PROTOCOL_VERSION) {
          this.fail(
            new Error(
              `Adapter speaks protocol ${message.protocol}; runner expects ${PROTOCOL_VERSION}.`,
            ),
          )
          return
        }
        this.resolveReady()
        return
      case 'observation':
        this.observations.push(message.observation)
        return
      case 'ack':
      case 'done':
        this.settle(message.id)
        return
      case 'capabilities':
        this.settle(message.id, message)
        return
      case 'error': {
        const error = new Error(`Adapter error: ${message.message}`)
        if (message.id === undefined) {
          this.fail(error)
          return
        }
        this.settle(message.id, undefined, error)
        return
      }
      default:
        this.fail(new Error(`Unknown protocol message: ${JSON.stringify(message)}`))
    }
  }

  private settle(id: number, value?: AdapterCapabilities, error?: Error): void {
    const request = this.pending.get(id)
    if (request === undefined) return
    this.pending.delete(id)
    clearTimeout(request.timer)
    if (error === undefined) request.resolve(value)
    else request.reject(error)
  }

  private fail(error: Error): void {
    if (this.exited !== undefined) return
    this.exited = error
    this.rejectReady(error)
    for (const [id, request] of this.pending) {
      this.pending.delete(id)
      clearTimeout(request.timer)
      request.reject(error)
    }
    this.lines.close()
    this.child.kill()
  }
}
