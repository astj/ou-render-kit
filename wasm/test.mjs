// Checks ou-render.wasm with the phrases and notes that the Swift tests use, and shows how to call it.
// usage: node wasm/test.mjs
import { readFileSync } from 'node:fs'

const read = (path) => readFileSync(new URL(path, import.meta.url))
const { every, phrases } = JSON.parse(read('../Tests/OuWavtoolTests/Fixtures/phrases.json'))
const recording = JSON.parse(read('../Hifisampler/Tests/OuHifisamplerTests/Fixtures/notes.json'))
const KINDS = { convergence: 0, coalesce: 1, simple: 2 }
const NOTE_BYTES = 64, HIFISAMPLER_NOTE_BYTES = 168

const module = new WebAssembly.Module(read('ou-render.wasm'))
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

/** Writes the note to a new one, which has to be freed. */
function writeHifisamplerNote(item, { tone, bends, bendInterval }) {
  const note = kit.malloc(HIFISAMPLER_NOTE_BYTES)
  kit.OuHifisamplerNoteInit(note)
  const view = new DataView(kit.memory.buffer, note, HIFISAMPLER_NOTE_BYTES)
  const integer = (offset, value) => view.setInt32(offset, value, true), double = (offset, value) => view.setFloat64(offset, value, true)
  integer(0, inputs.samples)
  integer(4, inputs.harmonic)
  integer(8, samples.length)
  ;[item.offset, item.consonant, item.cutoff, item.duration].forEach((value, i) => double(32 + 8 * i, value))
  // Those that the item does not have stay as they are.
  ;['velocity', 'volume', 'normalize', 'gender', 'tension', 'breathiness', 'voicing'].forEach((name, i) => {
    if (typeof item[name] === 'number') integer(64 + 4 * i, item[name])
  })
  integer(92, tone)
  integer(96, bends)
  integer(100, item.bends?.length ?? recording.bends.length)
  double(104, bendInterval)
  integer(112, inputs.tensionF0)
  integer(116, recording.tensionF0.length)
  integer(124, inputs.levelF0)
  integer(128, recording.levelF0.length)
  integer(136, item.seed ?? 0)
  integer(140, item.longestPiece ?? 0)
  view.setInt16(28, item.loop ?? 0, true)
  view.setInt16(30, item.amplitudeModulation ?? 0, true)
  return note
}

/** Sets the curves of a note, all of which have `count` points. Returns what to free. */
function setCurves(note, curves, count) {
  const view = new DataView(kit.memory.buffer, note, HIFISAMPLER_NOTE_BYTES)
  const placed = []
  ;['gender', 'tension', 'breathiness', 'voicing', 'growl'].forEach((name, i) => {
    if (!curves[name]) return
    const at = place(Float32Array.from(curves[name]))
    placed.push(at)
    // `place` can make the memory grow.
    new DataView(kit.memory.buffer).setInt32(note + 144 + 4 * i, at, true)
  })
  new DataView(kit.memory.buffer).setInt32(note + 164, count, true)
  return placed
}

/** Runs a note with `vocoder`, and frees it. */
function sample(note, vocoder) {
  const sampler = kit.OuHifisamplerCreate(note, 0)
  kit.free(note)
  const mel = [], f0 = [], frames = []
  let added = true
  for (let piece = 0; piece < kit.OuHifisamplerPieceCount(sampler); piece++) {
    const count = kit.OuHifisamplerFrameCount(sampler, piece)
    frames.push(count)
    const pitch = floats(kit.OuHifisamplerF0(sampler, piece), count).slice()
    f0.push(...pitch)
    for (const value of floats(kit.OuHifisamplerMel(sampler, piece), count * 128)) mel.push(value)
    const waveform = place(vocoder(pitch))
    added &&= kit.OuHifisamplerAddWaveform(sampler, piece, waveform, count * 512) === 1
    kit.free(waveform)
  }
  const count = kit.OuHifisamplerFinish(sampler)
  const output = floats(kit.OuHifisamplerSamples(sampler), count).slice()
  kit.OuHifisamplerFree(sampler)
  return { mel, f0, output, frames, added }
}

function compare(name, { mel, f0, output, added }, item, { everyMel, everySample }, tolerance) {
  const differences = [
    worst(f0, decode(item.f0, Float32Array), 1), worst(mel, decode(item.mel, Float32Array), everyMel),
    worst(output, decode(item.audio, Float32Array), everySample),
  ]
  check(`${name}: ${output.length} samples; f0, mel and audio off by ${differences.join(', ')}`,
    added && output.length === item.count && differences[0] < 1e-3 && differences[1] < 1e-4 && differences[2] < tolerance)
}

recording.notes.forEach((item, index) => {
  const note = writeHifisamplerNote(item, { tone: recording.tone, bends: inputs.bends, bendInterval: recording.bendInterval })
  compare(`note ${index}`, sample(note, sine), item, recording, 1e-4)
})

/** In the place of the vocoder for the notes with curves, with something high for growl. */
function harmonics(f0) {
  const output = new Float32Array(f0.length * 512)
  let phase = 0
  for (let i = 0; i < output.length; i++) {
    phase += f0[Math.floor(i / 512)] / 44100
    output[i] = 0.3 * Math.sin(2 * Math.PI * phase) + 0.15 * Math.sin(2 * Math.PI * 5 * phase) + 0.05 * Math.sin(2 * Math.PI * 17 * phase)
  }
  return output
}

const curved = JSON.parse(read('../Hifisampler/Tests/OuHifisamplerTests/Fixtures/curves.json'))
curved.notes.forEach((item, index) => {
  const bends = place(Int32Array.from(item.bends))
  const note = writeHifisamplerNote(item, { tone: item.tone, bends, bendInterval: item.bendInterval })
  const placed = setCurves(note, item, item.bends.length)
  compare(`note with curves ${index}`, sample(note, harmonics), item, curved, 1e-5)
  for (const at of [...placed, bends]) kit.free(at)
})

// A curve that stays at a value does what the field does.
{
  const fields = { gender: -30, tension: 45, breathiness: -20, voicing: 70 }
  const run = (values, curves) => {
    const item = { ...recording.notes[0], ...values }
    const note = writeHifisamplerNote(item, { tone: recording.tone, bends: inputs.bends, bendInterval: recording.bendInterval })
    const placed = curves ? setCurves(note, curves, 3) : []
    const result = sample(note, sine)
    for (const at of placed) kit.free(at)
    return result
  }
  const byField = run(fields)
  const byCurve = run({ gender: 0, tension: 0, breathiness: 0, voicing: 100 },
    Object.fromEntries(Object.entries(fields).map(([name, value]) => [name, [value, value, value]])))
  const same = (a, b) => a.length === b.length && a.every((value, i) => Object.is(value, b[i]))
  check('flat curves and fields', ['mel', 'f0', 'output'].every((name) => same(byField[name], byCurve[name])))
}
process.exitCode = failures ? 1 : 0
