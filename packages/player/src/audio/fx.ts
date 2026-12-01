import type { FxProcessor } from '@sprout/core'

/** dBFS to linear gain. */
export const dbToGain = (db: number): number => Math.pow(10, db / 20)

const clamp = (value: number, min: number, max: number): number =>
  Math.min(max, Math.max(min, value))

interface BuiltFx {
  readonly input: AudioNode
  readonly output: AudioNode
  set(property: string, value: number, at: number): void
}

const FILTER_TYPE: Record<string, BiquadFilterType> = {
  lowpass: 'lowpass',
  highpass: 'highpass',
  bandpass: 'bandpass',
  peaking: 'peaking',
  lowshelf: 'lowshelf',
  highshelf: 'highshelf',
}

const buildFilter = (context: BaseAudioContext, fx: FxProcessor): BuiltFx => {
  const node = context.createBiquadFilter()
  node.type = FILTER_TYPE[fx.type] ?? 'lowpass'

  return {
    input: node,
    output: node,
    set(property, value, at) {
      if (property === 'cutoffHz') node.frequency.setTargetAtTime(clamp(value, 20, 24000), at, 0.01)
      else if (property === 'q') node.Q.setTargetAtTime(clamp(value, 0.05, 20), at, 0.01)
      else if (property === 'gainDb') node.gain.setTargetAtTime(value, at, 0.01)
    },
  }
}

const buildCompressor = (context: BaseAudioContext): BuiltFx => {
  const node = context.createDynamicsCompressor()

  return {
    input: node,
    output: node,
    set(property, value, at) {
      if (property === 'thresholdDb') node.threshold.setTargetAtTime(value, at, 0.01)
      else if (property === 'ratio') node.ratio.setTargetAtTime(clamp(value, 1, 20), at, 0.01)
      else if (property === 'attackMs') node.attack.setTargetAtTime(value / 1000, at, 0.01)
      else if (property === 'releaseMs') node.release.setTargetAtTime(value / 1000, at, 0.01)
      else if (property === 'kneeDb') node.knee.setTargetAtTime(value, at, 0.01)
    },
  }
}

const buildDelay = (context: BaseAudioContext): BuiltFx => {
  const input = context.createGain()
  const output = context.createGain()
  const dry = context.createGain()
  const wet = context.createGain()
  const delay = context.createDelay(5)
  const feedback = context.createGain()

  input.connect(dry)
  dry.connect(output)

  input.connect(delay)
  delay.connect(wet)
  wet.connect(output)

  delay.connect(feedback)
  feedback.connect(delay)

  dry.gain.value = 0.7
  wet.gain.value = 0.3
  feedback.gain.value = 0.3

  return {
    input,
    output,
    set(property, value, at) {
      if (property === 'timeMs')
        delay.delayTime.setTargetAtTime(clamp(value, 0, 5000) / 1000, at, 0.01)
      else if (property === 'feedback')
        feedback.gain.setTargetAtTime(clamp(value, 0, 0.99), at, 0.01)
      else if (property === 'mix') {
        dry.gain.setTargetAtTime(1 - clamp(value, 0, 1), at, 0.01)
        wet.gain.setTargetAtTime(clamp(value, 0, 1), at, 0.01)
      }
    },
  }
}

const build = (context: BaseAudioContext, fx: FxProcessor): BuiltFx | undefined => {
  switch (fx.type) {
    case 'gain': {
      const node = context.createGain()
      return {
        input: node,
        output: node,
        set(property, value, at) {
          if (property === 'gainDb') node.gain.setTargetAtTime(dbToGain(value), at, 0.01)
        },
      }
    }
    case 'lowpass':
    case 'highpass':
    case 'bandpass':
    case 'peaking':
    case 'lowshelf':
    case 'highshelf':
      return buildFilter(context, fx)
    case 'compressor':
      return buildCompressor(context)
    case 'delay':
      return buildDelay(context)
  }
}

export interface FxChain {
  readonly input: AudioNode
  readonly output: AudioNode
  /** Apply a parameter to one processor; returns false when it is bypassed or unknown. */
  set(fxId: string, property: string, value: number, at: number): boolean
}

/**
 * Build an ordered FX chain (spec.md FX-1…FX-4). Bypassed processors are skipped;
 * their parameters become no-ops rather than errors.
 */
export function createFxChain(
  context: BaseAudioContext,
  processors: readonly FxProcessor[] | undefined,
): FxChain {
  const input = context.createGain()
  const setters = new Map<string, BuiltFx['set']>()
  let tail: AudioNode = input

  for (const processor of processors ?? []) {
    if (processor.bypass === true) continue

    const built = build(context, processor)
    if (built === undefined) continue

    tail.connect(built.input)
    tail = built.output
    setters.set(processor.id, built.set)
  }

  return {
    input,
    output: tail,
    set(fxId, property, value, at) {
      const setter = setters.get(fxId)
      if (setter === undefined) return false
      setter(property, value, at)
      return true
    },
  }
}
