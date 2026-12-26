// Checks the functions of cseparation.h in worldline.wasm, and shows how to call them.
// usage: node wasm/test-separation.mjs
import { readFileSync } from 'node:fs'

const module = new WebAssembly.Module(readFileSync(new URL('worldline.wasm', import.meta.url)))
// Only there for messages of the C++ library when the program ends.
const imports = {}
for (const { module: from, name } of WebAssembly.Module.imports(module)) (imports[from] ??= {})[name] = () => 8
const kit = new WebAssembly.Instance(module, imports).exports
kit._initialize()

const BINS = 1025
// The memory can grow with any call, so that views of it do not last.
const floats = (at, count) => new Float32Array(kit.memory.buffer, at, count)
function place(values) {
  const at = kit.malloc(Math.max(4, values.length * 4))
  floats(at, values.length).set(values)
  return at
}

const voice = Float32Array.from({ length: 150000 }, (_, i) => 0.3 * Math.sin((2 * Math.PI * 220 * i) / 44100) + 0.1 * Math.sin((i * i) % 1009))
for (const [share, longest, expected] of [[1, 0, 1], [0.5, 0, 1], [0.5, 100000, 3]]) {
  const samples = place(voice)
  const separation = kit.SeparationCreate(samples, voice.length, longest)
  kit.free(samples)
  const pieces = kit.SeparationPieceCount(separation)
  for (let piece = 0; piece < pieces; piece++) {
    const count = 2 * BINS * kit.SeparationFrameCount(separation, piece)
    const spectrum = floats(kit.SeparationSpectrum(separation, piece), count).slice()
    // The network goes here, with [1, 2, BINS, frames]. It can be asynchronous: nothing in the module waits for it.
    const mask = place(spectrum.map((_, i) => (i < count / 2 ? share : 0)))
    if (kit.SeparationApplyMask(separation, piece, mask, count) !== 1) throw new Error('the mask was refused')
    kit.free(mask)
  }
  const harmonic = floats(kit.SeparationHarmonic(separation), voice.length).slice()
  kit.SeparationFree(separation)
  const difference = harmonic.reduce((most, value, i) => Math.max(most, Math.abs(value - voice[i] * share)), 0)
  const passed = pieces === expected && difference < 1e-6
  console.log(passed ? 'ok  ' : 'FAIL', `${pieces} pieces, off by ${difference}`)
  if (!passed) process.exitCode = 1
}
