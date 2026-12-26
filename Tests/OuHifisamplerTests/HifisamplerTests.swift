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

private struct Input {
    var note = OuHifisamplerNote()
    var samples = Fixtures.samples
    var harmonic: [Float]? = Fixtures.harmonic
    var bends = Fixtures.all.bends
    var tensionF0 = Fixtures.all.tensionF0
    var levelF0 = Fixtures.all.levelF0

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
                            return OuHifisamplerCreate(&note, &status)
                        }
                    }
                }
            }
        }
    }
}

private struct Output {
    var mel: [[Float]] = []
    var f0: [[Float]] = []
    var audio: [Float] = []

    /// Nothing when the note cannot be made.
    init?(_ input: Input, status: inout Int32) {
        guard let sampler = input.create(&status) else { return nil }
        defer { OuHifisamplerFree(sampler) }
        for piece in 0..<OuHifisamplerPieceCount(sampler) {
            let frames = Int(OuHifisamplerFrameCount(sampler, piece))
            mel.append(Array(UnsafeBufferPointer(start: OuHifisamplerMel(sampler, piece), count: frames * 128)))
            f0.append(Array(UnsafeBufferPointer(start: OuHifisamplerF0(sampler, piece), count: frames)))
            #expect(OuHifisamplerFinish(sampler) == -1)
            let waveform = sine(f0.last!)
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
            input.bends = .init(repeating: integer(3), count: [0, 1, 2, 3, 100][i % 5])
            (input.note.offset, input.note.consonant, input.note.cutoff) = (number(100), number(50), number(-200))
            (input.note.duration, input.note.bendInterval) = (number(300), number(5))
            (input.note.velocity, input.note.volume, input.note.normalize) = (integer(100), integer(100), integer(86))
            (input.note.gender, input.note.tension) = (integer(0), integer(0))
            (input.note.breathiness, input.note.voicing, input.note.tone) = (integer(0), integer(100), integer(60))
            (input.note.start, input.note.length, input.note.longestPiece) = (integer(0), integer(0), integer(256))
            (input.note.tensionF0Start, input.note.levelF0Start) = (integer(0), integer(0))
            input.tensionF0 = input.tensionF0.map(number)
            if let output = Output(input) {
                made += 1
                #expect((output.mel + output.f0 + [output.audio]).joined().allSatisfy { $0.isFinite })
            }
        }
        #expect(made > 0)
    }
}
