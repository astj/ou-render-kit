// Checks the functions of cphrase.h in ou-render.wasm, and shows how to call them.
// usage: node wasm/test-phrase.mjs
import { readFileSync } from 'node:fs'

const module = new WebAssembly.Module(readFileSync(new URL('ou-render.wasm', import.meta.url)))
// Only there for messages of the C++ library when the program ends.
const imports = {}
for (const { module: from, name } of WebAssembly.Module.imports(module)) (imports[from] ??= {})[name] = () => 8
const kit = new WebAssembly.Instance(module, imports).exports
kit._initialize()

const BINS = 1025, HOP = 441, RATE = 44100
const OK = 1, EMPTY = 0, MISSING = -1, FAILED = -2
// The memory can grow with any call, so that views of it do not last.
const view = (Type, at, count) => new Type(kit.memory.buffer, at, count)
function place(Type, values) {
  const at = kit.malloc(Math.max(8, values.length * Type.BYTES_PER_ELEMENT))
  view(Type, at, values.length).set(values)
  return at
}

// The structs: pointers and int32_t take 4 bytes, doubles are at multiples of 8.
/** `PhraseSource`, 56 bytes. */
function writeSource(at, { samples, harmonics = 0, f0, averageF0, hopSize, firstFrame, sampleCount, frameCount, totalSamples, totalFrames, peak }) {
  const data = new DataView(kit.memory.buffer, at, 56)
  data.setUint32(0, samples, true)
  data.setUint32(4, harmonics, true)
  data.setUint32(8, f0, true)
  data.setFloat64(16, averageF0, true)
  ;[hopSize, firstFrame, sampleCount, frameCount, totalSamples, totalFrames].forEach((value, i) => data.setInt32(24 + 4 * i, value, true))
  data.setFloat32(48, peak, true)
}
/** `PhraseSegment`, 104 bytes. */
function writeSegment(at, segment) {
  const data = new DataView(kit.memory.buffer, at, 104)
  const { offset, consonant, cutoff, skip, stretchedLength, position, length, fadeIn, fadeOut, gender, breathiness } = segment
  ;[offset, consonant, cutoff, skip, stretchedLength, position, length, fadeIn, fadeOut, gender, breathiness]
    .forEach((value, i) => data.setFloat64(8 * i, value, true))
  ;[segment.velocity, segment.volume, segment.normalize, segment.modulation].forEach((value, i) => data.setInt32(88 + 4 * i, value, true))
}
/** `PhraseRange`, 12 bytes. */
function readRange(at) {
  const data = new DataView(kit.memory.buffer, at, 12)
  return { from: data.getInt32(0, true), to: data.getInt32(4, true), gain: data.getFloat32(8, true) }
}

function check(passed, text) {
  console.log(passed ? 'ok  ' : 'FAIL', text)
  if (!passed) process.exitCode = 1
}

const voice = Float32Array.from({ length: 66150 }, (_, i) => 0.3 * Math.sin((2 * Math.PI * 220 * i) / RATE) + 0.01 * Math.sin((i * i) % 1009))
const f0 = new Float64Array(voice.length / HOP).fill(220)
const samples = place(Float32Array, voice), harmonics = place(Float32Array, voice.map((v) => v * 0.8)), pitch = place(Float64Array, f0)
const source = kit.malloc(56), segment = kit.malloc(104), range = kit.malloc(12)
const note = {
  offset: 200, consonant: 100, cutoff: 500, skip: 20, stretchedLength: 620, position: 0, length: 600, fadeIn: 50, fadeOut: 50,
  gender: 0.5, breathiness: 0.5, velocity: 100, volume: 100, normalize: 86, modulation: 100,
}

for (const withHarmonics of [false, true]) {
  writeSource(source, {
    samples, harmonics: withHarmonics ? harmonics : 0, f0: pitch, averageF0: 220, hopSize: HOP, firstFrame: 0,
    sampleCount: voice.length, frameCount: f0.length, totalSamples: voice.length, totalFrames: f0.length, peak: 0.31,
  })
  const phrase = kit.PhraseCreate(HOP, withHarmonics ? 1 : 0)
  check(kit.PhraseReserve(phrase, 500 + note.length) === OK, 'reserve')
  check(kit.PhraseFrameCount(phrase) === 0, 'reserve leaves phrase empty')
  for (const position of [0, 500]) {
    writeSegment(segment, { ...note, position })
    check(kit.PhraseFindRange(source, segment, range) === OK, 'range')
    const { from, to, gain } = readRange(range)
    // `int64_t` comes as a BigInt.
    const size = Number(kit.PhraseAnalysisSize(source, range))
    check(from === 18 && to === 102 && gain > 0 && size === (to - from) * BINS * (withHarmonics ? 3 : 2), `frames ${from}..${to}, gain ${gain}`)
    const analysis = kit.malloc(size * 4)
    if (withHarmonics && position === 500) {
      const rd = kit.malloc((to - from) * 8)
      check(kit.PhraseAnalyzeWithRd(source, range, analysis, rd) === OK, 'analysis with Rd')
      check(kit.PhraseAddWithRd(phrase, source, segment, range, analysis, rd) === OK, 'added with Rd')
      kit.free(rd)
    } else {
      check(kit.PhraseAnalyze(source, range, analysis) === OK, 'analysis')
      check(kit.PhraseAdd(phrase, source, segment, range, analysis) === OK, 'added')
    }
    kit.free(analysis)
  }
  writeSegment(segment, { ...note, cutoff: 1400 })
  check(kit.PhraseFindRange(source, segment, range) === EMPTY, 'nothing left of the recording')
  writeSegment(segment, { ...note, offset: NaN })
  check(kit.PhraseFindRange(source, segment, range) === FAILED, 'not a number')
  writeSegment(segment, note)
  new DataView(kit.memory.buffer).setInt32(source + 36, 50, true) // frame_count
  check(kit.PhraseFindRange(source, segment, range) === MISSING, 'not all given')

  const curve = place(Float64Array, [330])
  check(kit.PhraseSetPitch(phrase, curve, 1) === OK, 'pitch')
  kit.free(curve)
  const frames = kit.PhraseFrameCount(phrase)
  const voiced = view(Float64Array, kit.PhraseF0(phrase), frames).filter((value) => value > 0)
  check(frames === 111 && voiced.length > 80 && voiced.every((value) => Math.abs(value - 330) < 1), `${frames} frames, ${voiced.length} voiced`)
  const count = kit.PhraseSampleCount(phrase), output = kit.malloc(count * 4)
  // `uint64_t` goes as a BigInt.
  check(kit.PhraseSynthesize(phrase, 0.5, 1, 7n, output) === OK, 'synthesis')
  const audio = view(Float32Array, output, count)
  const peak = audio.reduce((most, value) => Math.max(most, Math.abs(value)), 0)
  // With the pitch estimator of the engine.
  const found = place(Float64Array, new Float64Array(kit.F0FrameCount(count, RATE, 10, 2)))
  const estimates = view(Float64Array, found, kit.F0(output, count, RATE, 10, 2, found)).filter((value) => value > 0).sort()
  const median = estimates[estimates.length >> 1]
  kit.free(found)
  const audible = view(Float32Array, output, count)
  check(audible.every(Number.isFinite) && peak > 0.1 && peak < 2 && Math.abs(median - 330) < 5, `${count} samples, peak ${peak}, ${median} Hz`)
  kit.free(output)
  kit.PhraseFree(phrase)
}

/** `PhraseCurves`, 16 bytes: a pointer for each, 0 for what does not change. */
function setCurves(phrase, { gender, breathiness, tension, voicing }) {
  const given = [gender, breathiness, tension, voicing], pointers = given.map((values) => (values ? place(Float64Array, values) : 0))
  const curves = place(Uint32Array, pointers)
  const result = kit.PhraseSetCurves(phrase, curves, Math.max(0, ...given.map((values) => values?.length ?? 0)))
  for (const at of [curves, ...pointers]) kit.free(at)
  return result
}

/** A phrase of one segment, sung with the curves if there are any. */
function sing(withHarmonics, curves, gender = note.gender) {
  writeSource(source, {
    samples, harmonics: withHarmonics ? harmonics : 0, f0: pitch, averageF0: 220, hopSize: HOP, firstFrame: 0,
    sampleCount: voice.length, frameCount: f0.length, totalSamples: voice.length, totalFrames: f0.length, peak: 0.31,
  })
  writeSegment(segment, { ...note, gender })
  const phrase = kit.PhraseCreate(HOP, withHarmonics ? 1 : 0)
  const results = [kit.PhraseFindRange(source, segment, range)]
  const analysis = kit.malloc(Number(kit.PhraseAnalysisSize(source, range)) * 4)
  results.push(kit.PhraseAnalyze(source, range, analysis), kit.PhraseAdd(phrase, source, segment, range, analysis))
  kit.free(analysis)
  if (curves) results.push(setCurves(phrase, curves))
  const pitches = place(Float64Array, [220])
  results.push(kit.PhraseSetPitch(phrase, pitches, 1))
  kit.free(pitches)
  const count = kit.PhraseSampleCount(phrase), output = kit.malloc(count * 4)
  results.push(kit.PhraseSynthesize(phrase, 0.5, 1, 7n, output))
  const audio = view(Float32Array, output, count).slice()
  kit.free(output)
  kit.PhraseFree(phrase)
  if (results.some((result) => result !== OK)) throw new Error(`a phrase failed: ${results}`)
  return audio
}
const difference = (a, b) => (a.length === b.length ? a.reduce((most, value, i) => Math.max(most, Math.abs(value - b[i])), 0) : Infinity)
const loudest = (audio) => audio.reduce((most, value) => Math.max(most, Math.abs(value)), 0)

for (const withHarmonics of [false, true]) {
  const name = withHarmonics ? 'with harmonics' : 'plain'
  const plain = sing(withHarmonics)
  check(difference(sing(withHarmonics, { gender: [0], breathiness: [0], tension: [0], voicing: [0] }), plain) === 0, `${name}: curves of 0 change nothing`)
  check(difference(sing(withHarmonics, {}), plain) === 0, `${name}: nor do none`)
  // Each on its own, so that none can take the place of another.
  const higher = sing(withHarmonics, { gender: [0.25] }), expected = sing(withHarmonics, undefined, 0.75)
  check(difference(higher, expected) < 1e-5 && difference(higher, plain) > 1e-3, `${name}: a gender curve is like the gender of the segment`)
  check(difference(sing(withHarmonics, { tension: [0.25] }), plain) > 1e-3, `${name}: a tension curve changes the sound`)
  check(difference(sing(withHarmonics, { breathiness: [0.4] }), plain) > 1e-5, `${name}: a breathiness curve changes the sound`)
  // The voice stops at frame 30. A pulse reaches half a transform to each side.
  const whisper = sing(withHarmonics, { voicing: [...Array(30).fill(0), -1] }), from = 30 * HOP - 1500, to = 30 * HOP + 1500
  check(difference(whisper.slice(0, from), plain.slice(0, from)) === 0 && loudest(whisper.slice(to)) < 0.5 * loudest(plain.slice(to)),
    `${name}: no voice after frame 30, peak ${loudest(whisper.slice(to))} instead of ${loudest(plain.slice(to))}`)
}
const unchanged = kit.PhraseCreate(HOP, 0)
check(['gender', 'breathiness', 'tension', 'voicing'].every((name) => setCurves(unchanged, { [name]: [0, NaN] }) === FAILED), 'curves that are not numbers')
check(setCurves(unchanged, { gender: [0.1] }) === OK && setCurves(unchanged, { gender: [0.1] }) === FAILED, 'curves are set once')
kit.PhraseFree(unchanged)

/** The samples after `PhraseApplyGains`, or undefined if it failed and left them alone. */
function applyGains(gains, ends) {
  const audio = place(Float32Array, Array(8).fill(2)), values = place(Float32Array, gains), positions = place(Int32Array, ends)
  const result = kit.PhraseApplyGains(audio, 8, values, positions, gains.length), changed = [...view(Float32Array, audio, 8)]
  for (const at of [audio, values, positions]) kit.free(at)
  if (result === OK) return changed.join(' ')
  return result === FAILED && changed.every((value) => value === 2) ? undefined : 'changed though it failed'
}
check(applyGains([0, 1, 0.5], [4, 6, 7]) === '0 0.5 1 1.5 2 1.5 1 1', 'gains: up in four samples, down in two, and held')
check(applyGains([0, 1, 3], [8, 100, 2 ** 31 - 1]) === '0 0.25 0.5 0.75 1 1.25 1.5 1.75', 'gains that end after the audio')
check(applyGains([], []) === '2 2 2 2 2 2 2 2', 'no gains')
check(applyGains([1, NaN], [4, 8]) === undefined, 'a gain that is not a number')
check(applyGains([0, 1, 0], [4, 3, 8]) === undefined, 'ends out of order')

/** 20 samples from 1 to 20 put into 12 of 9, all places given in samples. Undefined if it failed and left them alone. */
function applyDirect({ offset = 3.5, cutoff = -10.5, position = 2.5, envelope = [[0, 0], [4, 2], [6.5, 2]] }) {
  const ms = (count) => (count * 1000) / RATE
  const audio = place(Float32Array, Array(12).fill(9)), recording = place(Float32Array, Array.from({ length: 20 }, (_, i) => i + 1))
  // `PhraseEnvelopePoint`, 16 bytes: the time and the gain.
  const points = place(Float64Array, envelope.flatMap(([x, y]) => [ms(x), y]))
  const result = kit.PhraseApplyDirect(audio, 12, recording, 20, ms(offset), ms(cutoff), ms(position), points, envelope.length)
  const changed = [...view(Float32Array, audio, 12)]
  for (const at of [audio, recording, points]) kit.free(at)
  if (result === OK) return changed
  return changed.every((value) => value === 9) ? result : 'changed though it failed'
}
const isClose = (actual, expected) => Array.isArray(actual) && actual.every((value, i) => Math.abs(value - expected[i]) < 1e-5)
// Sample 4 of the recording comes first: 4 * 0, 5 * 0.5, 6 * 1, 7 * 1.5, and then twice the samples until the envelope ends.
check(isClose(applyDirect({}), [9, 9, 0, 2.5, 6, 10.5, 16, 18, 20, 9, 9, 9]), 'direct: with its envelope, in the place of what was there')
check(isClose(applyDirect({ cutoff: -3.5 }), [9, 9, 0, 2.5, 6, 9, 9, 9, 9, 9, 9, 9]), 'direct: up to a cutoff from the offset')
check(isClose(applyDirect({ cutoff: 14.5 }), [9, 9, 0, 2.5, 6, 9, 9, 9, 9, 9, 9, 9]), 'direct: up to a cutoff from the end')
check(isClose(applyDirect({ position: -2.5 }), [6, 10.5, 16, 18, 20, 9, 9, 9, 9, 9, 9, 9]), 'direct: from before the audio')
check(applyDirect({ cutoff: 17.5 }) === EMPTY, 'direct: nothing left of the recording')
check(['offset', 'cutoff', 'position'].every((name) => applyDirect({ [name]: NaN }) === FAILED), 'direct: places that are not numbers')
check([[[NaN, 1]], [[0, NaN]], [[4, 1], [3, 1]], []].every((envelope) => applyDirect({ envelope }) === FAILED), 'direct: envelopes that make no sense')

/** Two renderings blended, or the result if it failed. */
function blend(a, b, ratios) {
  const [first, second, amounts] = [a, b, ratios].map((values) => place(Float32Array, values)), length = Math.max(a.length, b.length)
  const output = kit.malloc(length * 4), result = kit.PhraseBlend(first, a.length, second, b.length, amounts, ratios.length, output)
  const audio = view(Float32Array, output, length).slice()
  for (const at of [first, second, amounts, output]) kit.free(at)
  return result === OK ? audio : result
}
const tone = (length, level) => Float32Array.from({ length }, (_, i) => level * Math.sin((2 * Math.PI * 440 * i) / RATE))
const quiet = tone(8192, 0.1), loud = tone(8192, 0.4), middle = blend(quiet, loud, [0.5])
check(difference(blend(quiet, loud, [0]), quiet) === 0 && difference(blend(quiet, loud, [1]), loud) === 0, 'blend: each as it is')
// Halfway in decibels, and 5/6 of that.
check(difference(middle.slice(2048, 6144), tone(8192, 0.2 * (5 / 6)).slice(2048, 6144)) < 2e-3, `blend: between the two, peak ${loudest(middle)}`)
check(blend(tone(100, 0.1), tone(1800, 0.1), [0.5]).every(Number.isFinite), 'blend: shorter than a frame')
check(blend(quiet, loud, [NaN]) === FAILED && blend(quiet, [0, Infinity], [0.5]) === FAILED, 'blend: values that are not numbers')
