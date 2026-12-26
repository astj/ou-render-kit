// Checks ou-classic.wasm with the phrases that the Swift tests use, and shows how to call it.
// usage: node wasm/test.mjs
import { readFileSync } from 'node:fs'

const read = (path) => readFileSync(new URL(path, import.meta.url))
const { every, phrases } = JSON.parse(read('../Tests/OuWavtoolTests/Fixtures/phrases.json'))
const KINDS = { convergence: 0, coalesce: 1, simple: 2 }
const NOTE_BYTES = 64

const module = new WebAssembly.Module(read('ou-classic.wasm'))
// Only there for messages of the C++ library when the program ends.
const imports = {}
for (const { module: from, name } of WebAssembly.Module.imports(module)) (imports[from] ??= {})[name] = () => 8
const kit = new WebAssembly.Instance(module, imports).exports
kit._initialize()

// The memory can grow with any call, so that views of it do not last.
const floats = (at, count) => new Float32Array(kit.memory.buffer, at, count)

function writeNote(at, { offset, skip, envelope, frequencies }) {
  const view = new DataView(kit.memory.buffer, at, NOTE_BYTES)
  view.setInt32(0, offset, true)
  view.setInt32(4, skip, true)
  envelope.forEach((value, i) => view.setFloat32(8 + 4 * i, value, true))
  frequencies.forEach((value, i) => view.setFloat64(48 + 8 * i, value, true))
}

function decode(base64, Type) {
  const bytes = Uint8Array.from(Buffer.from(base64, 'base64'))
  return new Type(bytes.buffer)
}

let failures = 0
function check(name, passed) {
  if (!passed) failures++
  console.log(passed ? 'ok  ' : 'FAIL', name)
}

phrases.forEach(({ notes, results }, index) => {
  for (const [name, expected] of Object.entries(results)) {
    const note = kit.malloc(NOTE_BYTES), positions = kit.malloc(8)
    const tool = kit.OuWavtoolCreate(KINDS[name])
    let accepted = true
    for (const item of notes) {
      const audio = Float32Array.from(decode(item.samples, Int16Array), (x) => x / 32768)
      const samples = kit.malloc(Math.max(4, audio.length * 4))
      floats(samples, audio.length).set(audio)
      writeNote(note, item)
      kit.OuWavtoolFrequencyPositions(note, item.asked, positions)
      accepted &&= [...new Int32Array(kit.memory.buffer, positions, 2)].every((p, i) => p === item.positions[i])
      accepted &&= kit.OuWavtoolAdd(tool, note, samples, audio.length) === 1
      kit.free(samples)
    }
    const count = kit.OuWavtoolFinish(tool)
    const output = floats(kit.OuWavtoolSamples(tool), count).slice()
    kit.OuWavtoolFree(tool)
    kit.free(positions)
    kit.free(note)
    const some = decode(expected.samples, Float32Array)
    let difference = 0
    some.forEach((value, i) => { difference = Math.max(difference, Math.abs(output[i * every] - value)) })
    check(`phrase ${index}, ${name}: ${count} samples, off by ${difference}`, accepted && count === expected.count && difference < 1e-5)
  }
})
process.exitCode = failures ? 1 : 0
