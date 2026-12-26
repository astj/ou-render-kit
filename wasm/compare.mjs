// Checks that worldline.wasm sounds the same as the one in a checkout of OpenUtau.
// usage: node wasm/compare.mjs <OpenUtau checkout>
import { readFileSync } from 'node:fs'
import { join } from 'node:path'

if (!process.argv[2]) throw new Error('usage: node wasm/compare.mjs <OpenUtau checkout>')
const RATE = 44100, HOP = 441, FFT = 2048, BINS = FFT / 2 + 1, FRAME_MS = 10

function instantiate(path) {
  const module = new WebAssembly.Module(readFileSync(path))
  const imports = {}
  let exports
  for (const { module: from, name } of WebAssembly.Module.imports(module)) {
    (imports[from] ??= {})[name] = (size) => {
      if (name !== 'emscripten_resize_heap') throw new Error(`${name} was called`)
      const { memory } = exports
      memory.grow(Math.ceil(((size >>> 0) - memory.buffer.byteLength) / 65536))
      return 1
    }
  }
  exports = new WebAssembly.Instance(module, imports).exports
  ;(exports._initialize ?? exports.__wasm_call_ctors)()
  return exports
}

/** The one of OpenUtau has no `malloc` to call, so data goes far above the memory it takes for itself. */
function allocator({ memory, malloc }) {
  if (malloc) return malloc
  let top = memory.buffer.byteLength + 256 * 2 ** 20
  return (size) => {
    const at = top
    top += Math.ceil(size / 16) * 16
    if (top > memory.buffer.byteLength) memory.grow(Math.ceil((top - memory.buffer.byteLength) / 65536))
    return at
  }
}

function render(engine, samples, method, curves) {
  const allocate = allocator(engine)
  const doubles = (values) => {
    const at = allocate(values.length * 8)
    new Float64Array(engine.memory.buffer, at, values.length).set(values)
    return at
  }
  const read = (at, count) => new Float64Array(engine.memory.buffer, at, count).slice()

  const input = allocate(samples.length * 4)
  new Float32Array(engine.memory.buffer, input, samples.length).set(samples)
  const frames = engine.F0FrameCount(samples.length, RATE, FRAME_MS, method)
  const f0 = doubles(new Float64Array(frames))
  engine.F0(input, samples.length, RATE, FRAME_MS, method, f0)
  const config = allocate(64)
  engine.InitAnalysisConfig(config, RATE, HOP, FFT)
  const spectrum = doubles(new Float64Array(frames * BINS)), aperiodicity = doubles(new Float64Array(frames * BINS))
  engine.WorldAnalysisF0In(config, input, samples.length, f0, frames, spectrum, aperiodicity)

  const higher = doubles(read(f0, frames).map((f) => f * 1.5))
  const count = engine.WorldSynthesisSampleCount(frames, FRAME_MS, RATE)
  const output = doubles(new Float64Array(count))
  const parameters = curves.map((curve) => doubles(Float64Array.from({ length: frames }, (_, i) => curve(i / frames))))
  engine.WorldSynthesis(higher, frames, spectrum, 0, BINS, aperiodicity, 0, FFT, FRAME_MS, RATE, output, ...parameters)
  return { f0: read(f0, frames), output: read(output, count) }
}

// Three seconds of a voice-like tone with vibrato and some noise.
let seed = 1
const samples = Float32Array.from({ length: RATE * 3 }, (_, i) => {
  const t = i / RATE
  let x = 0
  for (let h = 1; h <= 20; h++) x += Math.sin(h * (2 * Math.PI * 220 * t + 0.2 * Math.sin(2 * Math.PI * 5 * t))) / h
  seed = (seed * 48271) % 2147483647
  return 0.2 * x + 0.01 * (seed / 2147483647 - 0.5)
})
const ours = new URL('./worldline.wasm', import.meta.url)
const theirs = join(process.argv[2], 'runtimes/wasm/native/worldline.wasm')
const constant = (value) => () => value
/** Gender, tension, breathiness, voicing. */
const curves = {
  neutral: [constant(0.5), constant(0.5), constant(0.5), constant(1)],
  moving: [(t) => 0.3 + 0.4 * t, (t) => t, (t) => 1 - t, (t) => 1 - t / 2],
}
for (const method of [0, 1, 2]) {
  for (const [kind, values] of Object.entries(curves)) {
    const a = render(instantiate(ours), samples, method, values), b = render(instantiate(theirs), samples, method, values)
    const peak = b.output.reduce((m, x) => Math.max(m, Math.abs(x)), 0)
    const difference = a.output.reduce((m, x, i) => Math.max(m, Math.abs(x - b.output[i])), 0)
    console.log(`f0 method ${method}, ${kind}: peak ${peak.toFixed(3)}, largest difference ${difference}`)
    if (a.output.length !== b.output.length || a.f0.length !== b.f0.length || !(peak > 0.1) || !(difference < 1e-9)) process.exitCode = 1
  }
}
