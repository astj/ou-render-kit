import CPhrase
import Foundation
import Testing

struct PhraseTests {
    private static let hop = 441

    /// A second and a half of a tone with vibrato and a bit of noise, with its pitch per frame.
    private struct Recording {
        var samples: [Float]
        var f0: [Double]
        let hop: Int

        init(hop: Int = PhraseTests.hop) {
            self.hop = hop
            var phase = 0.0
            samples = (0..<66_150).map { i in
                phase += 2 * .pi * 220 * (1 + 0.02 * sin(2 * .pi * 5 * Double(i) / 44100)) / 44100
                return Float(0.3 * sin(phase) + 0.1 * sin(2 * phase) + 0.01 * sin(Double(i * i % 1009)))
            }
            f0 = (0..<(66_150 / hop)).map { 220 * (1 + 0.02 * sin(2 * .pi * 5 * Double($0 * hop) / 44100)) }
        }

        /// What is given to the library: all of it, or `frames`. With harmonics, the harmonic part is made up.
        func withSource<T>(frames: Range<Int>? = nil, harmonics: Bool = false, _ body: (inout PhraseSource) throws -> T) rethrows -> T {
            let frames = frames ?? 0..<f0.count
            let lower = min(samples.count, frames.lowerBound * hop)
            let part = Array(samples[lower..<(frames.upperBound == f0.count ? samples.count : frames.upperBound * hop)])
            let harmonic = part.map { $0 * 0.8 }
            let pitch = Array(f0[frames])
            return try part.withUnsafeBufferPointer { part in
                try harmonic.withUnsafeBufferPointer { harmonic in
                    try pitch.withUnsafeBufferPointer { pitch in
                        var source = PhraseSource(samples: part.baseAddress, harmonics: harmonics ? harmonic.baseAddress : nil,
                                                  f0: pitch.baseAddress, average_f0: 220, hop_size: Int32(hop),
                                                  first_frame: Int32(frames.lowerBound), sample_count: Int32(part.count),
                                                  frame_count: Int32(pitch.count), total_samples: Int32(samples.count),
                                                  total_frames: Int32(f0.count), peak: 0.41)
                        return try body(&source)
                    }
                }
            }
        }
    }

    private static func segment(at position: Double) -> PhraseSegment {
        PhraseSegment(offset: 200, consonant: 100, cutoff: 500, skip: 20, stretched_length: 620, position: position, length: 600,
                      fade_in: 50, fade_out: 50, gender: 0.5, breathiness: 0.5, velocity: 100, volume: 100, normalize: 86,
                      modulation: 100)
    }

    private struct Added {
        var result: PhraseResult
        var range = PhraseRange()
        var analysis: [Float] = []
    }

    private func add(_ segment: PhraseSegment, of recording: Recording, frames: Range<Int>? = nil, to phrase: OpaquePointer,
                     harmonics: Bool = false) -> Added {
        recording.withSource(frames: frames, harmonics: harmonics) { source in
            var segment = segment
            var range = PhraseRange()
            let found = PhraseFindRange(&source, &segment, &range)
            guard found == kPhraseOk else { return Added(result: found) }
            var analysis = [Float](repeating: 0, count: Int(PhraseAnalysisSize(&source, &range)))
            let analyzed = PhraseAnalyze(&source, &range, &analysis)
            guard analyzed == kPhraseOk else { return Added(result: analyzed, range: range) }
            return Added(result: PhraseAdd(phrase, &source, &segment, &range, analysis), range: range, analysis: analysis)
        }
    }

    private func synthesize(_ phrase: OpaquePointer, tension: Double = 0.5, seed: UInt64 = 1) -> [Float] {
        var output = [Float](repeating: .nan, count: Int(PhraseSampleCount(phrase)))
        #expect(PhraseSynthesize(phrase, tension, 1, seed, &output) == kPhraseOk)
        return output
    }

    private func pitches(_ phrase: OpaquePointer) -> [Double] {
        Array(UnsafeBufferPointer(start: PhraseF0(phrase), count: Int(PhraseFrameCount(phrase))))
    }

    /// Rising zero crossings per second.
    private func frequency(_ samples: ArraySlice<Float>) -> Double {
        Double(zip(samples, samples.dropFirst()).count { $0 < 0 && $1 >= 0 }) * 44100 / Double(samples.count)
    }

    private func peak(_ samples: [Float]) -> Float { samples.map(abs).max() ?? 0 }

    @Test(arguments: [false, true]) func phrase(harmonics: Bool) throws {
        let recording = Recording(hop: harmonics ? 220 : 441)
        let phrase = try #require(PhraseCreate(Int32(recording.hop), harmonics ? 1 : 0))
        defer { PhraseFree(phrase) }
        for position in [0.0, 500, 1000] {
            let added = add(Self.segment(at: position), of: recording, to: phrase, harmonics: harmonics)
            #expect(added.result == kPhraseOk)
            #expect(added.analysis.count == Int(added.range.to - added.range.from) * Int(kPhraseBins) * (harmonics ? 3 : 2))
        }
        let frameMs = Double(recording.hop) / 44.1
        #expect(PhraseFrameCount(phrase) == Int32((1600 / frameMs).rounded(.toNearestOrEven)) + 1)
        #expect(PhraseSetPitch(phrase, [330], 1) == kPhraseOk)
        #expect(PhraseSetPitch(phrase, [330], 1) == kPhraseFailed, "only once")
        #expect(add(Self.segment(at: 0), of: recording, to: phrase, harmonics: harmonics).result == kPhraseFailed, "nothing after it")
        let voiced = pitches(phrase).filter { $0 > 100 }
        #expect(voiced.count > 100 && voiced.allSatisfy { abs($0 - 330) < 20 })
        let audio = synthesize(phrase)
        #expect(audio.allSatisfy { $0.isFinite })
        #expect(peak(audio) > 0.1 && peak(audio) < 2)
        #expect(abs(frequency(audio[8820..<61740]) - 330) < 20)
        #expect(audio == synthesize(phrase), "the same again")
        #expect(audio != synthesize(phrase, tension: 1))
    }

    @Test(arguments: [false, true]) func partOfARecording(harmonics: Bool) throws {
        let recording = Recording()
        var results: [(Added, [Float])] = []
        // Frames 18 to 102 get analyzed.
        for frames in [nil, 18..<104] {
            let phrase = try #require(PhraseCreate(441, harmonics ? 1 : 0))
            defer { PhraseFree(phrase) }
            let added = add(Self.segment(at: 0), of: recording, frames: frames, to: phrase, harmonics: harmonics)
            #expect(added.result == kPhraseOk)
            #expect(PhraseSetPitch(phrase, [220], 1) == kPhraseOk)
            results.append((added, synthesize(phrase)))
        }
        #expect(results[0].0.range.from == 18 && results[0].0.range.to == 102)
        #expect(results[0].0.range.from == results[1].0.range.from && results[0].0.range.to == results[1].0.range.to)
        #expect(results[0].0.range.gain == results[1].0.range.gain)
        #expect(results[0].0.analysis == results[1].0.analysis)
        #expect(results[0].1 == results[1].1)
    }

    @Test func nothingToAdd() throws {
        let recording = Recording()
        let phrase = try #require(PhraseCreate(441, 0))
        defer { PhraseFree(phrase) }
        #expect(PhraseSampleCount(phrase) == 0)
        #expect(PhraseSynthesize(phrase, 0.5, 1, 0, nil) == kPhraseOk)
        let good = add(Self.segment(at: 0), of: recording, to: phrase)
        #expect(good.result == kPhraseOk)
        let before = (pitches(phrase), synthesize(phrase))

        var empty = Self.segment(at: 700)
        empty.cutoff = 1400
        #expect(add(empty, of: recording, to: phrase).result == kPhraseEmpty)
        #expect(add(Self.segment(at: 700), of: recording, frames: 19..<104, to: phrase).result == kPhraseMissing)
        #expect(add(Self.segment(at: 700), of: recording, frames: 18..<101, to: phrase).result == kPhraseMissing)
        for bad in [\PhraseSegment.offset, \.cutoff, \.position, \.length, \.gender, \.stretched_length] {
            for value in [Double.nan, .infinity, -2e9] {
                var segment = Self.segment(at: 700)
                segment[keyPath: bad] = value
                #expect(add(segment, of: recording, to: phrase).result == kPhraseFailed)
            }
        }
        var long = Self.segment(at: 0)
        long.length = 1e9
        #expect(add(long, of: recording, to: phrase).result == kPhraseFailed)
        var broken = recording
        broken.f0[50] = .nan
        #expect(add(Self.segment(at: 700), of: broken, to: phrase).result == kPhraseFailed)
        broken = recording
        broken.samples[20000] = .infinity
        #expect(add(Self.segment(at: 700), of: broken, to: phrase).result == kPhraseFailed)
        #expect(add(Self.segment(at: 700), of: recording, to: phrase, harmonics: true).result == kPhraseFailed)
        recording.withSource { source in
            var segment = Self.segment(at: 700)
            var range = good.range
            var analysis = good.analysis
            range.to += 1
            #expect(PhraseAdd(phrase, &source, &segment, &range, analysis) == kPhraseFailed)
            range = PhraseRange(from: -1, to: 200, gain: 1)
            #expect(PhraseAnalysisSize(&source, &range) == 0)
            #expect(PhraseAnalyze(&source, &range, &analysis) == kPhraseFailed)
            range = good.range
            analysis[7] = .nan
            #expect(PhraseAdd(phrase, &source, &segment, &range, analysis) == kPhraseFailed)
        }
        #expect(PhraseSetPitch(phrase, [.nan], 1) == kPhraseFailed)
        #expect(PhraseSetPitch(phrase, [1e6], 1) == kPhraseFailed)
        #expect(PhraseSetPitch(phrase, nil, 1) == kPhraseFailed)
        #expect(pitches(phrase) == before.0)
        #expect(synthesize(phrase) == before.1)

        #expect(PhraseCreate(63, 0) == nil && PhraseCreate(2049, 0) == nil && PhraseCreate(1025, 1) == nil)
    }

    /// At these pitches next to an unvoiced frame, the engine would write past a buffer.
    @Test func lowPitch() throws {
        var recording = Recording()
        for frame in stride(from: 40, to: 100, by: 20) { recording.f0[frame] = 0 }
        let phrase = try #require(PhraseCreate(441, 0))
        defer { PhraseFree(phrase) }
        #expect(add(Self.segment(at: 0), of: recording, to: phrase).result == kPhraseOk)
        #expect(PhraseSetPitch(phrase, [22], 1) == kPhraseOk)
        #expect(pitches(phrase).contains(22))
        #expect(synthesize(phrase).allSatisfy { $0.isFinite })
    }

    @Test func note() throws {
        let recording = Recording()
        let phrase = try #require(PhraseCreate(441, 0))
        defer { PhraseFree(phrase) }
        var segment = Self.segment(at: 0)
        (segment.volume, segment.normalize, segment.modulation) = (100, 0, 0)
        recording.withSource { source in
            var range = PhraseRange()
            #expect(PhraseFindRange(&source, &segment, &range) == kPhraseOk)
            #expect(range.gain == 1)
            var analysis = [Float](repeating: 0, count: Int(PhraseAnalysisSize(&source, &range)))
            #expect(PhraseAnalyze(&source, &range, &analysis) == kPhraseOk)
            #expect(PhraseSetNote(phrase, &source, &segment, &range, analysis, -2, 70) == kPhraseOk)
            #expect(PhraseSetNote(phrase, &source, &segment, &range, analysis, -2, 70) == kPhraseFailed, "not empty")
            #expect(PhraseAdd(phrase, &source, &segment, &range, analysis) == kPhraseFailed)
        }
        #expect(PhraseFrameCount(phrase) == 70)
        let source = pitches(phrase)
        #expect(source[0] == source[1] && source[0] == source[2], "the first frame repeats")
        #expect(source.last == source[64], "and the last")
        #expect(PhraseSetPitch(phrase, [440, 441], 2) == kPhraseOk)
        #expect(pitches(phrase) == [440] + [Double](repeating: 441, count: 69))
        let audio = synthesize(phrase)
        #expect(audio.count == 30429)
        #expect(audio.allSatisfy { $0.isFinite })
        #expect(peak(audio) > 0.1)
    }

    /// The last frame repeats the one before it, with all that was changed about it. That is what a note does at its end.
    @Test(arguments: [(1, 0.5), (0.5, 1)]) func lastFrame(gender: Double, breathiness: Double) throws {
        let recording = Recording()
        var segment = Self.segment(at: 0)
        (segment.fade_out, segment.modulation, segment.gender, segment.breathiness) = (0, 0, gender, breathiness)
        let phrase = try #require(PhraseCreate(441, 0)), note = try #require(PhraseCreate(441, 0))
        defer { [phrase, note].forEach(PhraseFree) }
        let added = add(segment, of: recording, to: phrase)
        #expect(added.result == kPhraseOk)
        recording.withSource { source in
            var range = added.range
            #expect(PhraseSetNote(note, &source, &segment, &range, added.analysis, 2, PhraseFrameCount(phrase)) == kPhraseOk)
        }
        for each in [phrase, note] { #expect(PhraseSetPitch(each, [220], 1) == kPhraseOk) }
        let ends = [phrase, note].map { synthesize($0).suffix(2000) }
        #expect(zip(ends[0], ends[1]).allSatisfy { abs($0 - $1) < 1e-5 })
    }

    /// Divided in 64 bits, as OpenUtau does. The analysis can make much of the last bit.
    @Test func gain() {
        let recording = Recording()
        recording.withSource { source in
            var segment = Self.segment(at: 0)
            let peak = recording.samples[(18 * 441)..<(102 * 441)].lazy.map(abs).max()!
            let weight = Float(1 / (1 + exp(-5.0)))
            let level = Double(peak * weight + source.peak * (1 - weight))
            for amount: Int32 in 0...100 {
                segment.normalize = amount
                var range = PhraseRange()
                #expect(PhraseFindRange(&source, &segment, &range) == kPhraseOk)
                #expect(range.gain == Float(pow(0.5 / level, Double(amount) * 0.01)))
            }
        }
    }
}
