/**
 * A deliberately small fake of the Web Audio graph, used by tests only. It records
 * connections, scheduled starts/stops and AudioParam writes so the runtime can be
 * asserted without a browser.
 */

export interface ParamEvent {
  readonly method: string
  readonly value: number
  readonly time: number
  readonly extra?: number
}

export class FakeParam {
  value: number
  readonly events: ParamEvent[] = []

  constructor(value = 0) {
    this.value = value
  }

  setValueAtTime(value: number, time: number): this {
    this.value = value
    this.events.push({ method: 'setValueAtTime', value, time })
    return this
  }

  linearRampToValueAtTime(value: number, time: number): this {
    this.value = value
    this.events.push({ method: 'linearRamp', value, time })
    return this
  }

  exponentialRampToValueAtTime(value: number, time: number): this {
    this.value = value
    this.events.push({ method: 'exponentialRamp', value, time })
    return this
  }

  setTargetAtTime(value: number, time: number, constant: number): this {
    this.value = value
    this.events.push({ method: 'setTarget', value, time, extra: constant })
    return this
  }

  setValueCurveAtTime(values: Float32Array, time: number, duration: number): this {
    this.value = values[values.length - 1] ?? this.value
    this.events.push({ method: 'setValueCurve', value: this.value, time, extra: duration })
    return this
  }

  cancelScheduledValues(time: number): this {
    this.events.push({ method: 'cancel', value: this.value, time })
    return this
  }
}

export class FakeNode {
  readonly outputs: FakeNode[] = []
  disconnected = false

  connect<T extends FakeNode>(target: T): T {
    this.outputs.push(target)
    return target
  }

  disconnect(): void {
    this.disconnected = true
    this.outputs.length = 0
  }
}

export class FakeGainNode extends FakeNode {
  readonly gain = new FakeParam(1)
}

export class FakePannerNode extends FakeNode {
  readonly pan = new FakeParam(0)
}

export class FakeBufferSource extends FakeNode {
  buffer: AudioBuffer | null = null
  readonly playbackRate = new FakeParam(1)
  readonly detune = new FakeParam(0)
  loop = false
  onended: (() => void) | null = null
  readonly starts: Array<{ when: number; offset: number; duration?: number }> = []
  readonly stops: number[] = []

  start(when = 0, offset = 0, duration?: number): void {
    this.starts.push({ when, offset, ...(duration === undefined ? {} : { duration }) })
  }

  stop(when = 0): void {
    this.stops.push(when)
  }
}

export class FakeBiquadFilter extends FakeNode {
  type = 'lowpass'
  readonly frequency = new FakeParam(350)
  readonly Q = new FakeParam(1)
  readonly gain = new FakeParam(0)
}

export class FakeCompressor extends FakeNode {
  readonly threshold = new FakeParam(-24)
  readonly knee = new FakeParam(30)
  readonly ratio = new FakeParam(12)
  readonly attack = new FakeParam(0.003)
  readonly release = new FakeParam(0.25)
}

export class FakeDelay extends FakeNode {
  readonly delayTime = new FakeParam(0)
}

export class FakeAudioContext {
  currentTime = 0
  sampleRate = 48000
  readonly destination = new FakeNode()
  readonly gains: FakeGainNode[] = []
  readonly sources: FakeBufferSource[] = []
  readonly filters: FakeBiquadFilter[] = []
  readonly compressors: FakeCompressor[] = []
  readonly delays: FakeDelay[] = []

  createGain(): FakeGainNode {
    const node = new FakeGainNode()
    this.gains.push(node)
    return node
  }

  createStereoPanner(): FakePannerNode {
    return new FakePannerNode()
  }

  createBufferSource(): FakeBufferSource {
    const node = new FakeBufferSource()
    this.sources.push(node)
    return node
  }

  createBiquadFilter(): FakeBiquadFilter {
    const node = new FakeBiquadFilter()
    this.filters.push(node)
    return node
  }

  createDynamicsCompressor(): FakeCompressor {
    const node = new FakeCompressor()
    this.compressors.push(node)
    return node
  }

  createDelay(): FakeDelay {
    const node = new FakeDelay()
    this.delays.push(node)
    return node
  }

  async decodeAudioData(data: ArrayBuffer): Promise<AudioBuffer> {
    return {
      duration: data.byteLength / 96000,
      sampleRate: this.sampleRate,
      numberOfChannels: 2,
      length: data.byteLength,
    } as AudioBuffer
  }
}

export const asAudioContext = (context: FakeAudioContext): AudioContext =>
  context as unknown as AudioContext
