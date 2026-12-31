import COuHifisampler
import Foundation
import Testing

/// A recording and notes made of it, with a sine in the place of the vocoder. `wasm/test.mjs` reads the same file.
private struct Fixtures: Decodable {
    struct Note: Decodable {
        var offset, consonant, cutoff, duration: Double
        var velocity, volume, normalize, gender, tension, breathiness, voicing, longestPiece: Int32
        var seed: UInt32
        /// Frames of each.
        var pieces: [Int]
        /// Of all pieces.
        var f0: Data
        /// Not all values.
        var mel, audio: Data
        var count: Int
    }

    /// 16 bits each.
    var samples, harmonic: Data
    var tensionF0, levelF0: [Double]
    var tone: Int32
    var bends: [Int32]
    var bendInterval: Double
    var everyMel, everySample: Int
    var notes: [Note]

    static let all = try! JSONDecoder().decode(
        Fixtures.self, from: Data(contentsOf: Bundle.module.url(forResource: "notes", withExtension: "json", subdirectory: "Fixtures")!))
    static let samples = audio(all.samples), harmonic = audio(all.harmonic)

    private static func audio(_ data: Data) -> [Float] { data.array(of: Int16.self).map { Float($0) / 32768 } }
}

/// Notes with curves, the loop or amplitude modulation, with the values of OpenUtau's Hifisampler for the recording of `Fixtures`. `wasm/test.mjs` reads it too.
private struct CurveFixtures: Decodable {
    struct Note: Decodable {
        var offset, consonant, cutoff, duration, bendInterval: Double
        var velocity, volume, normalize, tone: Int32
        var bends: [Int32]
        var loop, amplitudeModulation: Int16?
        var gender, tension, breathiness, voicing, growl: [Float]?
        var f0, mel, audio: Data
        var count: Int
    }

    var everyMel, everySample: Int
    var notes: [Note]

    static let all = try! JSONDecoder().decode(
        CurveFixtures.self, from: Data(contentsOf: Bundle.module.url(forResource: "curves", withExtension: "json", subdirectory: "Fixtures")!))
}

private extension Data {
    func array<T: BitwiseCopyable>(of type: T.Type) -> [T] {
        withUnsafeBytes { bytes in stride(from: 0, to: bytes.count, by: MemoryLayout<T>.stride).map { bytes.loadUnaligned(fromByteOffset: $0, as: T.self) } }
    }
}

/// Starts anew each time.
private func sine(_ f0: [Float]) -> [Float] {
    var phase = 0.0
    return f0.indices.flatMap { frame -> [Float] in
        let first = Double(f0[frame]), change = Double(f0[min(frame + 1, f0.count - 1)]) - first
        let start = phase
        phase += (first * 512 + change * 252) / 44100
        return (0..<512).map { i in
            let periods = (first * Double(i + 1) + change * Double(i * (i + 1)) / 1024) / 44100
            return Float(0.3 * sin(2 * .pi * (start + periods)))
        }
    }
}

/// All that are there have as many points.
private struct Curves {
    var gender, tension, breathiness, voicing, growl: [Float]?

    func attached<T>(to note: inout OuHifisamplerNote, _ body: (inout OuHifisamplerNote) -> T) -> T {
        let all = [gender, tension, breathiness, voicing, growl]
        guard all.contains(where: { $0 != nil }) else { return body(&note) }
        let count = all.compactMap { $0?.count }.first!
        let joined = all.flatMap { $0 ?? Array(repeating: 0, count: count) }
        return joined.withUnsafeBufferPointer { joined in
            let at = all.indices.map { all[$0] == nil ? nil : joined.baseAddress! + $0 * count }
            (note.genderCurve, note.tensionCurve, note.breathinessCurve, note.voicingCurve, note.growlCurve) = (at[0], at[1], at[2], at[3], at[4])
            note.curveCount = Int32(count)
            return body(&note)
        }
    }
}

private struct Input {
    var note = OuHifisamplerNote()
    var samples = Fixtures.samples
    var harmonic: [Float]? = Fixtures.harmonic
    var bends = Fixtures.all.bends
    var tensionF0 = Fixtures.all.tensionF0
    var levelF0 = Fixtures.all.levelF0
    var curves = Curves()

    init(_ note: Fixtures.Note) {
        OuHifisamplerNoteInit(&self.note)
        (self.note.offset, self.note.consonant, self.note.cutoff, self.note.duration) = (note.offset, note.consonant, note.cutoff, note.duration)
        (self.note.velocity, self.note.volume, self.note.normalize, self.note.gender) = (note.velocity, note.volume, note.normalize, note.gender)
        (self.note.tension, self.note.breathiness, self.note.voicing) = (note.tension, note.breathiness, note.voicing)
        (self.note.tone, self.note.bendInterval) = (Fixtures.all.tone, Fixtures.all.bendInterval)
        (self.note.seed, self.note.longestPiece) = (note.seed, note.longestPiece)
    }

    /// Keeps only a part of the recording.
    mutating func crop(to range: Range<Int>) {
        (note.start, note.length) = (Int32(range.lowerBound), Int32(samples.count))
        note.peak = samples.lazy.map(abs).max()!
        samples = Array(samples[range])
        harmonic = harmonic.map { Array($0[range]) }
        (note.tensionF0Start, note.levelF0Start) = (Int32(range.lowerBound / 256), Int32(range.lowerBound / 441))
        tensionF0 = Array(tensionF0[(range.lowerBound / 256)...(range.upperBound / 256)])
        levelF0 = Array(levelF0[(range.lowerBound / 441)...(range.upperBound / 441)])
    }

    func create(_ status: inout Int32) -> OpaquePointer? {
        var note = note
        return samples.withUnsafeBufferPointer { samples in
            (harmonic ?? []).withUnsafeBufferPointer { voiced in
                bends.withUnsafeBufferPointer { bends in
                    tensionF0.withUnsafeBufferPointer { tensionF0 in
                        levelF0.withUnsafeBufferPointer { levelF0 in
                            (note.samples, note.count) = (samples.baseAddress, Int32(samples.count))
                            note.harmonic = harmonic == nil ? nil : voiced.baseAddress
                            (note.bends, note.bendCount) = (bends.baseAddress, Int32(bends.count))
                            (note.tensionF0, note.tensionF0Count) = (tensionF0.baseAddress, Int32(tensionF0.count))
                            (note.levelF0, note.levelF0Count) = (levelF0.baseAddress, Int32(levelF0.count))
                            return curves.attached(to: &note) { OuHifisamplerCreate(&$0, &status) }
                        }
                    }
                }
            }
        }
    }
}

/// In the place of the vocoder, for `CurveFixtures`: it goes on from frame to frame, with something high for growl.
private func harmonics(_ f0: [Float]) -> [Float] {
    var phase = 0.0
    return (0..<(f0.count * 512)).map { i in
        phase += Double(f0[i / 512]) / 44100
        return Float(0.3 * sin(2 * .pi * phase) + 0.15 * sin(2 * .pi * 5 * phase) + 0.05 * sin(2 * .pi * 17 * phase))
    }
}

private struct Output {
    var mel: [[Float]] = []
    var f0: [[Float]] = []
    var audio: [Float] = []

    /// Nothing when the note cannot be made.
    init?(_ input: Input, status: inout Int32, vocoder: ([Float]) -> [Float] = sine) {
        guard let sampler = input.create(&status) else { return nil }
        defer { OuHifisamplerFree(sampler) }
        for piece in 0..<OuHifisamplerPieceCount(sampler) {
            let frames = Int(OuHifisamplerFrameCount(sampler, piece))
            mel.append(Array(UnsafeBufferPointer(start: OuHifisamplerMel(sampler, piece), count: frames * 128)))
            f0.append(Array(UnsafeBufferPointer(start: OuHifisamplerF0(sampler, piece), count: frames)))
            #expect(OuHifisamplerFinish(sampler) == -1)
            let waveform = vocoder(f0.last!)
            #expect(OuHifisamplerAddWaveform(sampler, piece, waveform, Int32(waveform.count - 1)) == 0)
            #expect(OuHifisamplerAddWaveform(sampler, piece, waveform, Int32(waveform.count)) == 1)
        }
        let count = OuHifisamplerFinish(sampler)
        audio = Array(UnsafeBufferPointer(start: OuHifisamplerSamples(sampler), count: Int(count)))
    }

    init?(_ input: Input) {
        var status: Int32 = 0
        self.init(input, status: &status)
    }
}

/// A plain loop: long notes take minutes with the generic ones, in a debug build with a sanitizer.
private func allFinite(_ values: [Float]) -> Bool {
    values.withUnsafeBufferPointer { values in
        var i = 0
        while i < values.count && values[i].isFinite { i += 1 }
        return i == values.count
    }
}

private func difference(_ a: [Float], _ b: [Float]) -> Float { a.count == b.count ? zip(a, b).map { abs($0 - $1) }.max() ?? 0 : .infinity }

struct HifisamplerTests {
    @Test(arguments: Fixtures.all.notes.indices) func notes(index: Int) throws {
        let all = Fixtures.all, expected = all.notes[index]
        let output = try #require(Output(Input(expected)))
        #expect(output.f0.map(\.count) == expected.pieces)
        #expect(difference(output.f0.flatMap { $0 }, expected.f0.array(of: Float.self)) < 1e-3)
        let mel = output.mel.flatMap { $0 }
        #expect(difference(stride(from: 0, to: mel.count, by: all.everyMel).map { mel[$0] }, expected.mel.array(of: Float.self)) < 1e-4)
        #expect(output.audio.count == expected.count)
        #expect(difference(stride(from: 0, to: output.audio.count, by: all.everySample).map { output.audio[$0] }, expected.audio.array(of: Float.self)) < 1e-4)
    }

    @Test(arguments: CurveFixtures.all.notes.indices) func curves(index: Int) throws {
        let all = CurveFixtures.all, expected = all.notes[index]
        var input = Input(Fixtures.all.notes[0])
        OuHifisamplerNoteInit(&input.note)
        (input.note.offset, input.note.consonant, input.note.cutoff, input.note.duration) =
            (expected.offset, expected.consonant, expected.cutoff, expected.duration)
        (input.note.velocity, input.note.volume, input.note.normalize) = (expected.velocity, expected.volume, expected.normalize)
        (input.note.tone, input.note.bendInterval, input.bends) = (expected.tone, expected.bendInterval, expected.bends)
        (input.note.seed, input.note.longestPiece) = (0, 0)
        (input.note.loop, input.note.amplitudeModulation) = (expected.loop ?? 0, expected.amplitudeModulation ?? 0)
        input.curves = Curves(gender: expected.gender, tension: expected.tension, breathiness: expected.breathiness,
                              voicing: expected.voicing, growl: expected.growl)
        var status: Int32 = 0
        let output = try #require(Output(input, status: &status, vocoder: harmonics))
        #expect(difference(output.f0.flatMap { $0 }, expected.f0.array(of: Float.self)) < 1e-3)
        let mel = output.mel.flatMap { $0 }
        #expect(difference(stride(from: 0, to: mel.count, by: all.everyMel).map { mel[$0] }, expected.mel.array(of: Float.self)) < 1e-4)
        #expect(output.audio.count == expected.count)
        #expect(difference(stride(from: 0, to: output.audio.count, by: all.everySample).map { output.audio[$0] }, expected.audio.array(of: Float.self)) < 1e-5)
    }

    /// The part that a note needs is enough.
    @Test func partOfRecording() throws {
        var input = Input(Fixtures.all.notes[0])
        (input.note.offset, input.note.consonant, input.note.cutoff, input.note.duration) = (150, 20, -80, 200)
        let whole = try #require(Output(input))
        input.crop(to: 2100..<14700)
        let part = try #require(Output(input))
        #expect(part.mel == whole.mel && part.f0 == whole.f0 && part.audio == whole.audio)
        // What is not in the part counts for the volume.
        input.note.peak = 0.9
        #expect(try #require(Output(input)).mel != whole.mel)
    }

    /// The vowel is there forwards and backwards, and nothing from beyond the cutoff is.
    @Test func loop() throws {
        var input = Self.plain()
        (input.note.offset, input.note.consonant, input.note.cutoff, input.note.duration) = (150, 20, -80, 900)
        input.curves.breathiness = Self.curve { Float($0 % 70) - 30 }
        input.note.peak = input.samples.lazy.map(abs).max()!
        input.note.changedPeak = 0.9
        let stretched = try #require(Output(input))
        input.note.loop = 1
        let whole = try #require(Output(input))
        #expect(whole.f0 == stretched.f0 && whole.mel != stretched.mel)
        input.crop(to: 2100..<14700)
        let part = try #require(Output(input))
        #expect(part.mel == whole.mel && part.f0 == whole.f0 && part.audio == whole.audio)
    }

    @Test func nothingToLoop() throws {
        // Less than a frame of 2.9 ms.
        var input = Self.plain(), status: Int32 = 0
        (input.note.offset, input.note.consonant, input.note.cutoff) = (100, 50, -50.5)
        #expect(Output(input) != nil)
        input.note.loop = 1
        #expect(input.create(&status) == nil)
        #expect(status == Int32(OU_HIFISAMPLER_CONSONANT_EXCEEDS_CUTOFF.rawValue))
        // The consonant ends before the recording starts.
        (input.note.offset, input.note.consonant, input.note.cutoff) = (-100, 50, -300)
        #expect(Output(input) != nil)
    }

    @Test func amplitudeModulation() throws {
        func output(_ amount: Int16, cents: (Int) -> Int32) throws -> Output {
            var input = Self.plain()
            input.note.normalize = 0
            input.note.amplitudeModulation = amount
            input.bends = (0..<200).map(cents)
            return try #require(Output(input))
        }
        // 20 semitones per second.
        let rising = { Int32($0 * 10) }
        let plain = try output(0, cents: rising), louder = try output(50, cents: rising), quieter = try output(-50, cents: rising)
        #expect(louder.mel == plain.mel && louder.f0 == plain.f0)
        let gain = powf(5, 1e-4 * 50 * Float(1000 / Fixtures.all.bendInterval / 10))
        // The pitch does not rise before the note, which the first two frames still notice.
        #expect(difference(Array(louder.audio.dropFirst(1024)), plain.audio.dropFirst(1024).map { $0 * gain }) < 1e-4)
        #expect(difference(Array(quieter.audio.dropFirst(1024)), plain.audio.dropFirst(1024).map { $0 / gain }) < 1e-4)
        #expect(try output(100, cents: rising).audio == output(.max, cents: rising).audio)
        #expect(try output(100, cents: { _ in 0 }).audio == output(0, cents: { _ in 0 }).audio)
    }

    /// An estimate of the peak after the changes may be too low, but not too high without being heard.
    @Test func estimatedPeak() throws {
        var input = Input(Fixtures.all.notes[2])
        // Loud enough to be turned down for the vocoder.
        input.samples = input.samples.map { $0 * 2 }
        input.harmonic = input.harmonic!.map { $0 * 2 }
        let exact = try #require(Output(input))
        for estimate: Float in [0, 0.1, 0.55] {
            input.note.changedPeak = estimate
            #expect(try #require(Output(input)).mel == exact.mel)
        }
        input.note.changedPeak = 10
        #expect(try #require(Output(input)).mel != exact.mel)
    }

    @Test func harmonicPart() {
        var note = OuHifisamplerNote()
        OuHifisamplerNoteInit(&note)
        #expect(OuHifisamplerNeedsHarmonic(&note) == 0)
        (note.breathiness, note.voicing) = (-40, 60)
        #expect(OuHifisamplerNeedsHarmonic(&note) == 0)
        note.voicing = 100
        #expect(OuHifisamplerNeedsHarmonic(&note) == 1)
        var input = Input(Fixtures.all.notes[2]), status: Int32 = 0
        input.harmonic = nil
        #expect(input.create(&status) == nil)
        #expect(status == Int32(OU_HIFISAMPLER_NO_HARMONIC.rawValue))
    }

    @Test func noise() throws {
        var input = Input(Fixtures.all.notes[5])
        input.note.seed = 1
        let first = try #require(Output(input)), again = try #require(Output(input))
        input.note.seed = 2
        let other = try #require(Output(input))
        #expect(first.mel == again.mel && first.mel != other.mel)
    }

    @Test func tension() {
        let harmonic = Fixtures.harmonic, f0 = Fixtures.all.tensionF0
        func changed(_ tension: Double, target: [Double]? = nil) -> [Float] {
            var output = harmonic
            #expect(OuTension(harmonic, Int32(harmonic.count), f0, Int32(f0.count), tension, target, &output) == 1)
            return output
        }
        func energy(_ samples: [Float]) -> Float { samples.reduce(0) { $0 + $1 * $1 } }
        #expect(difference(changed(0), harmonic) < 1e-5)
        #expect(energy(changed(80)) > energy(harmonic) && energy(changed(-80)) < energy(harmonic))
        #expect(changed(80, target: f0) == changed(80))
        #expect(changed(80, target: f0.map { $0 * 2 }) != changed(80))
        var output: [Float] = [0]
        #expect(OuTension([.nan], 1, f0, 1, 10, nil, &output) == 0)
    }

    /// One value per bend point, over more than the note.
    private static func curve(_ value: (Int) -> Float) -> [Float] { (0..<200).map(value) }
    private static func flat(_ value: Float) -> [Float] { [value, value, value] }

    /// Something to apply curves to, which needs the harmonic part only when they make it so.
    private static func plain() -> Input {
        var input = Input(Fixtures.all.notes[0])
        (input.note.gender, input.note.tension, input.note.breathiness, input.note.voicing) = (0, 0, 0, 100)
        return input
    }

    @Test func noCurves() throws {
        var input = Input(Fixtures.all.notes[2])
        let expected = try #require(Output(input))
        input.note.curveCount = 100
        let without = try #require(Output(input))
        var note = input.note
        let value: [Float] = [50]
        value.withUnsafeBufferPointer { value in
            (note.genderCurve, note.tensionCurve, note.breathinessCurve, note.voicingCurve) =
                (value.baseAddress, value.baseAddress, value.baseAddress, value.baseAddress)
            note.growlCurve = value.baseAddress
            note.curveCount = 0
            input.note = note
            let empty = Output(input)
            #expect(empty?.mel == expected.mel && empty?.f0 == expected.f0 && empty?.audio == expected.audio)
        }
        #expect(without.mel == expected.mel && without.f0 == expected.f0 && without.audio == expected.audio)
    }

    /// Gender, tension, breathiness and voicing, in the fields, in flat curves, or in both.
    @Test(arguments: [[30, 0, 0, 100], [0, -60, 0, 100], [0, 70, 0, 100], [0, 0, 40, 100], [0, 0, -40, 100], [0, 0, 0, 30], [0, 0, -40, 60],
                      [-50, 45, -20, 70], [100, -100, 100, 0]] as [[Int32]])
    func flatCurves(values: [Int32]) throws {
        func output(field: [Int32], curves: [Float]?) throws -> Output {
            var input = Self.plain()
            (input.note.gender, input.note.tension, input.note.breathiness, input.note.voicing) = (field[0], field[1], field[2], field[3])
            if let curves {
                (input.curves.gender, input.curves.tension) = (Self.flat(curves[0]), Self.flat(curves[1]))
                (input.curves.breathiness, input.curves.voicing) = (Self.flat(curves[2]), Self.flat(curves[3]))
            }
            return try #require(Output(input))
        }
        let expected = try output(field: values, curves: nil)
        let added = values.enumerated().map { Float($1) - ($0 == 3 ? 100 : 0) }
        let halves: [Int32] = values.enumerated().map { $0 == 3 ? 100 - (100 - $1) / 2 : $1 / 2 }
        let rest = values.indices.map { Float(values[$0] - halves[$0]) + ($0 == 3 ? 100 : 0) }
        for other in [try output(field: [0, 0, 0, 100], curves: added.enumerated().map { $1 + ($0 == 3 ? 100 : 0) }),
                      try output(field: halves, curves: rest)] {
            #expect(other.mel == expected.mel && other.f0 == expected.f0 && other.audio == expected.audio)
        }
    }

    @Test func changingCurves() throws {
        let plain = try #require(Output(Self.plain()))
        let step = Self.curve { $0 < 40 ? 0 : 60 }
        for keyPath: WritableKeyPath<Curves, [Float]?> in [\.gender, \.tension, \.breathiness, \.voicing] {
            var input = Self.plain()
            input.curves[keyPath: keyPath] = keyPath == \.voicing ? step.map { 100 - $0 } : step
            let output = try #require(Output(input))
            // The sine in the place of the vocoder only follows the pitch.
            #expect(output.f0 == plain.f0 && output.mel != plain.mel)
            if keyPath == \.gender {
                let mel = output.mel.flatMap { $0 }, before = plain.mel.flatMap { $0 }
                #expect(mel.prefix(10 * 128) == before.prefix(10 * 128))
                #expect(mel.suffix(10 * 128) != before.suffix(10 * 128))
            }
        }
    }

    /// The last windows must be independent of earlier Bluestein kernels, even when the FFT size stays the same.
    @Test(arguments: [0, 60, -30]) func changingWindow(end: Int32) throws {
        var input = Self.plain()
        input.note.gender = end
        let fixed = try #require(Output(input)).mel.flatMap { $0 }
        input.note.gender = 0
        input.curves.gender = Self.curve { $0 < 40 ? 30 : Float(end) }
        let changing = try #require(Output(input)).mel.flatMap { $0 }
        #expect(changing.prefix(10 * 128) != fixed.prefix(10 * 128))
        #expect(changing.suffix(10 * 128) == fixed.suffix(10 * 128))
    }

    /// Breathiness and voicing that stay alike do without the harmonic part.
    @Test func changingTogether() throws {
        var input = Self.plain()
        input.harmonic = nil
        let plain = try #require(Output(input))
        // Values for which both gains come out the same to the last bit.
        let amounts: [Float] = [0, 10, 20, 40]
        input.curves.breathiness = Self.curve { -amounts[$0 / 7 % 4] }
        input.curves.voicing = Self.curve { 100 - amounts[$0 / 7 % 4] }
        let output = try #require(Output(input))
        #expect(output.mel != plain.mel)
        input.curves.voicing = Self.curve { 100 - amounts[$0 / 9 % 4] }
        var status: Int32 = 0
        #expect(input.create(&status) == nil)
        #expect(status == Int32(OU_HIFISAMPLER_NO_HARMONIC.rawValue))
    }

    @Test func growl() throws {
        var input = Self.plain()
        let plain = try #require(Output(input))
        input.curves.growl = Self.curve { _ in 0 }
        let none = try #require(Output(input))
        #expect(none.mel == plain.mel && none.f0 == plain.f0 && none.audio == plain.audio)
        // Only beyond the end of the note.
        input.curves.growl = Self.curve { $0 < 199 ? 0 : 100 }
        #expect(try #require(Output(input)).audio == plain.audio)
        input.curves.growl = Self.curve { $0 < 20 ? 0 : 80 }
        let output = try #require(Output(input))
        #expect(output.mel == plain.mel && output.f0 == plain.f0)
        #expect(output.audio.count == plain.audio.count && difference(output.audio, plain.audio) > 0.01)
        #expect(output.audio.allSatisfy { $0.isFinite })
    }

    @Test func partOfRecordingWithCurves() throws {
        var input = Self.plain()
        (input.note.offset, input.note.consonant, input.note.cutoff, input.note.duration) = (200, 20, -60, 200)
        input.curves.gender = Self.curve { Float($0 % 50) }
        input.curves.tension = Self.curve { 60 * sinf(Float($0) / 9) }
        input.curves.breathiness = Self.curve { Float($0 % 70) - 30 }
        input.curves.voicing = Self.curve { 100 - Float($0 % 60) }
        input.curves.growl = Self.curve { Float($0 % 90) }
        input.note.changedPeak = 0.9
        input.note.peak = input.samples.lazy.map(abs).max()!
        let whole = try #require(Output(input))
        input.crop(to: 1700..<input.samples.count)
        let part = try #require(Output(input))
        #expect(part.mel == whole.mel && part.f0 == whole.f0 && part.audio == whole.audio)
    }

    @Test func damagedCurves() {
        for keyPath: WritableKeyPath<Curves, [Float]?> in [\.gender, \.tension, \.breathiness, \.voicing, \.growl] {
            for value: Float in [.nan, .infinity, -.infinity] {
                var input = Self.plain(), status: Int32 = 0
                input.curves[keyPath: keyPath] = Self.curve { $0 == 150 ? value : 0 }
                #expect(input.create(&status) == nil)
                #expect(status == Int32(OU_HIFISAMPLER_BAD_NOTE.rawValue))
            }
        }
        var input = Self.plain(), status: Int32 = 0
        input.note.curveCount = -1
        #expect(input.create(&status) == nil)
        #expect(status == Int32(OU_HIFISAMPLER_BAD_NOTE.rawValue))
    }

    /// Nothing that a damaged file can lead to may end the program.
    @Test(arguments: 0..<4) func nonsense(part: Int) {
        let numbers = [.nan, .infinity, -1e300, -1e9, -5000, -1, 0, 1e-9, 1, 10, 200, 999, 1001, 1e5, 1e9, 1e300]
        let integers: [Int32] = [.min, -1000, -100, -1, 0, 1, 100, 200, 5000, .max]
        var made = 0
        for i in 0..<150 {
            func number(_ usual: Double) -> Double { Int.random(in: 0..<6) == 0 ? numbers.randomElement()! : usual }
            func integer(_ usual: Int32) -> Int32 { Int.random(in: 0..<6) == 0 ? integers.randomElement()! : usual }
            var input = Input(Fixtures.all.notes[i % 6])
            input.samples = Array(input.samples.prefix([17000, 0, 1, 255, 256, 1000, 17000, 17000][i % 8]))
            input.harmonic = Array(input.harmonic!.prefix(input.samples.count))
            input.bends = (0..<[0, 1, 2, 3, 100][i % 5]).map { _ in integer(3) }
            (input.note.loop, input.note.amplitudeModulation) = (.random(in: 0...1), [0, 0, 1, 100, .min, .max].randomElement()!)
            (input.note.offset, input.note.consonant, input.note.cutoff) = (number(100), number(50), number(-200))
            (input.note.duration, input.note.bendInterval) = (number(300), number(5))
            (input.note.velocity, input.note.volume, input.note.normalize) = (integer(100), integer(100), integer(86))
            (input.note.gender, input.note.tension) = (integer(0), integer(0))
            (input.note.breathiness, input.note.voicing, input.note.tone) = (integer(0), integer(100), integer(60))
            (input.note.start, input.note.length, input.note.longestPiece) = (integer(0), integer(0), integer(256))
            (input.note.tensionF0Start, input.note.levelF0Start) = (integer(0), integer(0))
            input.tensionF0 = input.tensionF0.map(number)
            let values: [Float] = [-.greatestFiniteMagnitude, -1e9, -101, -0.5, 0, 1e-9, 100, 101, 1e9, .greatestFiniteMagnitude]
            let points = [1, 2, 3, 100][Int.random(in: 0..<4)]
            func curve() -> [Float]? {
                Int.random(in: 0..<3) != 0 ? nil : (0..<points).map { _ in Bool.random() ? values.randomElement()! : .random(in: -100...200) }
            }
            input.curves = Curves(gender: curve(), tension: curve(), breathiness: curve(), voicing: curve(), growl: curve())
            if let output = Output(input) {
                made += 1
                #expect((output.mel + output.f0 + [output.audio]).allSatisfy(allFinite))
            }
        }
        #expect(made > 0)
    }
}
