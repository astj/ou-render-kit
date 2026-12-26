import COuWavtool
import Foundation
import Testing

/// Phrases and what comes out of them. `wasm/test.mjs` reads the same file.
private struct Fixtures: Decodable {
    struct Note: Decodable {
        var offset, skip, asked: Int32
        var envelope: [Float]
        var frequencies: [Double]
        var positions: [Int32]
        /// 16 bits each.
        var samples: Data
    }

    struct Result: Decodable {
        var count: Int
        /// Not all of them.
        var samples: Data
    }

    struct Phrase: Decodable {
        var notes: [Note]
        var results: [String: Result]
    }

    var every: Int
    var phrases: [Phrase]

    static let all = try! JSONDecoder().decode(
        Fixtures.self, from: Data(contentsOf: Bundle.module.url(forResource: "phrases", withExtension: "json", subdirectory: "Fixtures")!))
}

private extension Data {
    func array<T: BitwiseCopyable>(of type: T.Type) -> [T] {
        withUnsafeBytes { bytes in stride(from: 0, to: bytes.count, by: MemoryLayout<T>.stride).map { bytes.loadUnaligned(fromByteOffset: $0, as: T.self) } }
    }
}

private extension Fixtures.Note {
    var note: OuWavtoolNote {
        var note = OuWavtoolNote()
        (note.offset, note.skip, note.frequencies) = (offset, skip, (frequencies[0], frequencies[1]))
        withUnsafeMutableBytes(of: &note.envelope) { $0.copyBytes(from: envelope.withUnsafeBytes(Array.init)) }
        return note
    }

    var audio: [Float] { samples.array(of: Int16.self).map { Float($0) / 32768 } }
}

struct WavtoolTests {
    private static let kinds = [
        "convergence": OU_WAVTOOL_CONVERGENCE, "coalesce": OU_WAVTOOL_COALESCE, "simple": OU_WAVTOOL_SIMPLE,
    ]

    private func render(_ notes: [(OuWavtoolNote, [Float])], with kind: OuWavtoolKind) throws -> [Float] {
        let tool = try #require(OuWavtoolCreate(kind))
        defer { OuWavtoolFree(tool) }
        for (note, audio) in notes {
            var note = note
            #expect(OuWavtoolAdd(tool, &note, audio, Int32(audio.count)) == 1)
        }
        let count = OuWavtoolFinish(tool)
        return Array(UnsafeBufferPointer(start: OuWavtoolSamples(tool), count: Int(count)))
    }

    @Test(arguments: kinds.keys.sorted(), Fixtures.all.phrases.indices) func phrases(kind: String, index: Int) throws {
        let phrase = Fixtures.all.phrases[index], expected = phrase.results[kind]!
        let audio = try render(phrase.notes.map { ($0.note, $0.audio) }, with: Self.kinds[kind]!)
        #expect(audio.count == expected.count)
        let some = stride(from: 0, to: audio.count, by: Fixtures.all.every).map { audio[$0] }
        #expect(zip(some, expected.samples.array(of: Float.self)).allSatisfy { abs($0 - $1) < 1e-5 })
    }

    @Test func frequencyPositions() {
        for note in Fixtures.all.phrases.flatMap(\.notes) {
            var value = note.note, positions: [Int32] = [0, 0]
            OuWavtoolFrequencyPositions(&value, note.asked, &positions)
            #expect(positions == note.positions)
        }
    }

    @Test func quantize() {
        var samples: [Float] = [.nan, .infinity, -2, -1, -0.5, 0, 0.99999, 1, 5]
        OuQuantize(&samples, Int32(samples.count))
        #expect(samples == [0, 0, -32767, -32767, -16383, 0, 32766, 32767, 32767].map { $0 / 32768 })
    }

    @Test func peaksOfCoalesce() throws {
        var note = OuWavtoolNote()
        note.envelope = (.init(x: 0, y: 1), .init(x: 100, y: 1), .init(x: 200, y: 1), .init(x: 900, y: 1), .init(x: 1000, y: 1))
        let loud = try render([(note, .init(repeating: 2, count: 1000))], with: OU_WAVTOOL_COALESCE)
        #expect(loud.max()! <= 32767.0 / 32768 && loud.max()! > 0.95)
    }

    /// Nothing that a damaged file can lead to may end the program.
    @Test(arguments: kinds.keys.sorted()) func nonsense(kind: String) throws {
        let numbers: [Float] = [.nan, .infinity, -.infinity, 1e30, -1e30, 1e9, -5000, -1, 0, 0.5, 440, 3000, 1e5]
        let integers: [Int32] = [.min, -1 << 28, -5000, -1, 0, 1, 700, 5000, 1 << 20, .max]
        var random = SystemRandomNumberGenerator()
        let voice = (0..<4000).map { Float(sin(Double($0) / 30)) / 2 }
        for _ in 0..<3000 {
            let tool = try #require(OuWavtoolCreate(Self.kinds[kind]!))
            defer { OuWavtoolFree(tool) }
            for _ in 0..<4 {
                var note = OuWavtoolNote()
                let wild = Bool.random(using: &random)
                (note.offset, note.skip) = (wild ? integers.randomElement()! : .random(in: -3000...6000), wild ? integers.randomElement()! : .random(in: 0...900))
                note.frequencies = (Double(numbers.randomElement()!), wild ? 1e-300 : 230)
                withUnsafeMutableBytes(of: &note.envelope) { bytes in
                    let points = bytes.bindMemory(to: OuEnvelopePoint.self)
                    for i in 0..<5 { points[i] = .init(x: wild ? numbers.randomElement()! : Float(i * 900), y: wild ? numbers.randomElement()! : 1) }
                }
                let count = [0, 1, 6, 7, 79, 80, 300, 4000].randomElement()!
                // Far away notes are fine, but take a lot of memory.
                if note.offset > 1 << 20 && note.offset < .max { note.offset = 1 << 20 }
                var positions: [Int32] = [0, 0]
                OuWavtoolFrequencyPositions(&note, Int32(count), &positions)
                _ = OuWavtoolAdd(tool, &note, voice, Int32(count))
            }
            #expect(OuWavtoolFinish(tool) >= 0)
        }
        var note = OuWavtoolNote()
        let tool = OuWavtoolCreate(Self.kinds[kind]!)
        defer { OuWavtoolFree(tool) }
        #expect(OuWavtoolAdd(tool, &note, [.nan], 1) == 0)
        note.envelope.2.x = .infinity
        #expect(OuWavtoolAdd(tool, &note, [0], 1) == 0)
    }
}
