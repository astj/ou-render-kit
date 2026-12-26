// Checks ou-classic.wasm with the phrases and notes that the Swift tests use, and shows how to call it.
// usage: node wasm/test.mjs
import { readFileSync } from 'node:fs'

const read = (path) => readFileSync(new URL(path, import.meta.url))
const { every, phrases } = JSON.parse(read('../Tests/OuWavtoolTests/Fixtures/phrases.json'))
const recording = JSON.parse(read('../Tests/OuHifisamplerTests/Fixtures/notes.json'))
const KINDS = { convergence: 0, coalesce: 1, simple: 2 }
const NOTE_BYTES = 64, HIFISAMPLER_NOTE_BYTES = 168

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
/** Copies values to the memory of the module. Returns where they are. */
function place(values) {
  const at = kit.malloc(Math.max(8, values.byteLength))
  new values.constructor(kit.memory.buffer, at, values.length).set(values)
  return at
}

/** In the place of the vocoder. A real one can be asynchronous: nothing in the module waits for it. */
function sine(f0) {
  const output = new Float32Array(f0.length * 512)
  let start = 0
  f0.forEach((first, frame) => {
    const change = f0[Math.min(frame + 1, f0.length - 1)] - first
    for (let i = 0; i < 512; i++) {
      const periods = (first * (i + 1) + (change * i * (i + 1)) / 1024) / 44100
      output[frame * 512 + i] = 0.3 * Math.sin(2 * Math.PI * (start + periods))
    }
    start += (first * 512 + change * 252) / 44100
  })
  return output
}

function worst(actual, expected, step) {
  let difference = 0
  expected.forEach((value, i) => { difference = Math.max(difference, Math.abs(actual[i * step] - value)) })
  return difference
}

const audio = (base64) => Float32Array.from(decode(base64, Int16Array), (x) => x / 32768)
const samples = audio(recording.samples)
const inputs = {
  samples: place(samples), harmonic: place(audio(recording.harmonic)), bends: place(Int32Array.from(recording.bends)),
  tensionF0: place(Float64Array.from(recording.tensionF0)), levelF0: place(Float64Array.from(recording.levelF0)),
}

recording.notes.forEach((item, index) => {
  const note = kit.malloc(HIFISAMPLER_NOTE_BYTES)
  kit.OuHifisamplerNoteInit(note)
  const view = new DataView(kit.memory.buffer, note, HIFISAMPLER_NOTE_BYTES)
  const integer = (offset, value) => view.setInt32(offset, value, true), double = (offset, value) => view.setFloat64(offset, value, true)
  integer(0, inputs.samples)
  integer(4, inputs.harmonic)
  integer(8, samples.length)
  ;[item.offset, item.consonant, item.cutoff, item.duration].forEach((value, i) => double(32 + 8 * i, value))
  ;[item.velocity, item.volume, item.normalize, item.gender, item.tension, item.breathiness, item.voicing, recording.tone]
    .forEach((value, i) => integer(64 + 4 * i, value))
  integer(96, inputs.bends)
  integer(100, recording.bends.length)
  double(104, recording.bendInterval)
  integer(112, inputs.tensionF0)
  integer(116, recording.tensionF0.length)
  integer(124, inputs.levelF0)
  integer(128, recording.levelF0.length)
  integer(136, item.seed)
  integer(140, item.longestPiece)

  const sampler = kit.OuHifisamplerCreate(note, 0)
  kit.free(note)
  const mel = [], f0 = []
  for (let piece = 0; piece < kit.OuHifisamplerPieceCount(sampler); piece++) {
    const frames = kit.OuHifisamplerFrameCount(sampler, piece)
    const pitch = floats(kit.OuHifisamplerF0(sampler, piece), frames).slice()
    f0.push(...pitch)
    for (const value of floats(kit.OuHifisamplerMel(sampler, piece), frames * 128)) mel.push(value)
    const waveform = place(sine(pitch))
    check(`note ${index}, piece ${piece}: ${frames} frames`, kit.OuHifisamplerAddWaveform(sampler, piece, waveform, frames * 512) === 1)
    kit.free(waveform)
  }
  const count = kit.OuHifisamplerFinish(sampler)
  const output = floats(kit.OuHifisamplerSamples(sampler), count).slice()
  kit.OuHifisamplerFree(sampler)
  const differences = [
    worst(f0, decode(item.f0, Float32Array), 1), worst(mel, decode(item.mel, Float32Array), recording.everyMel),
    worst(output, decode(item.audio, Float32Array), recording.everySample),
  ]
  check(`note ${index}: ${count} samples; f0, mel and audio off by ${differences.join(', ')}`,
    count === item.count && differences[0] < 1e-3 && differences[1] < 1e-4 && differences[2] < 1e-4)
})
process.exitCode = failures ? 1 : 0
