import CPhrase
import CWorldline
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

    @Test func pyinPitch() {
        let samples = Recording().samples
        let length = Int32(samples.count)
        var pitch = [Double](repeating: 0, count: Int(F0FrameCount(length, 44100, 10, 2)))
        let count = F0(samples, length, 44100, 10, 2, &pitch)
        #expect(Int(count) == samples.count / Self.hop - 1)
        #expect(pitch.prefix(Int(count)).filter { (210...230).contains($0) }.count > Int(count) / 2)
    }

    @Test(arguments: [440, 441, 881, 882]) func shortPyinPitch(length: Int) {
        let samples = [Float](repeating: 0, count: length)
        var pitch = [Double](repeating: .nan, count: Int(F0FrameCount(Int32(length), 44100, 10, 2)))
        let count = F0(samples, Int32(length), 44100, 10, 2, &pitch)
        #expect(Int(count) == max(0, length / Self.hop - 1))
        #expect(pitch.allSatisfy { $0 == 0 })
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

    @Test func reserve() throws {
        let phrase = try #require(PhraseCreate(441, 0))
        defer { PhraseFree(phrase) }
        #expect(PhraseReserve(nil, 600) == kPhraseFailed)
        for end in [-1.0, .nan, .infinity, 700_000] {
            #expect(PhraseReserve(phrase, end) == kPhraseFailed)
        }
        #expect(PhraseReserve(phrase, 800) == kPhraseOk)
        #expect(PhraseFrameCount(phrase) == 0)
        let recording = Recording()
        #expect(add(Self.segment(at: 0), of: recording, to: phrase).result == kPhraseOk)
        #expect(PhraseFrameCount(phrase) == 61)
        #expect(PhraseReserve(phrase, 1100) == kPhraseFailed)
        #expect(add(Self.segment(at: 500), of: recording, to: phrase).result == kPhraseOk)
        #expect(PhraseFrameCount(phrase) == 111)
    }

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

    @Test func cachedRdMatchesAddAndSetNote() throws {
        let recording = Recording(hop: 220)
        let phrase = try #require(PhraseCreate(220, 1))
        let cached = try #require(PhraseCreate(220, 1))
        let note = try #require(PhraseCreate(220, 1))
        let cachedNote = try #require(PhraseCreate(220, 1))
        defer { [phrase, cached, note, cachedNote].forEach(PhraseFree) }

        try recording.withSource(harmonics: true) { source in
            var segment = Self.segment(at: 0)
            (segment.cutoff, segment.modulation) = (-800, 0)
            var range = PhraseRange()
            try #require(PhraseFindRange(&source, &segment, &range) == kPhraseOk)
            let size = Int(PhraseAnalysisSize(&source, &range))
            var analysis = [Float](repeating: 0, count: size)
            var cachedAnalysis = [Float](repeating: 0, count: size)
            var rd = [Double](repeating: 0, count: Int(range.to - range.from))
            try #require(PhraseAnalyze(&source, &range, &analysis) == kPhraseOk)
            try #require(PhraseAnalyzeWithRd(&source, &range, &cachedAnalysis, &rd) == kPhraseOk)
            #expect(cachedAnalysis.elementsEqual(analysis))
            try #require(!rd.isEmpty && rd.allSatisfy { $0.isFinite && $0 > 0 })

            var badRd = rd
            badRd[0] = .nan
            #expect(PhraseAddWithRd(cached, &source, &segment, &range, cachedAnalysis, badRd) == kPhraseFailed)
            #expect(PhraseAdd(phrase, &source, &segment, &range, analysis) == kPhraseOk)
            #expect(PhraseAddWithRd(cached, &source, &segment, &range, cachedAnalysis, rd) == kPhraseOk)

            let firstFrame: Int32 = -2
            let frameCount = PhraseFrameCount(phrase)
            try #require(frameCount > 0)
            #expect(PhraseSetNote(note, &source, &segment, &range, analysis, firstFrame, frameCount) == kPhraseOk)
            #expect(PhraseSetNoteWithRd(cachedNote, &source, &segment, &range, cachedAnalysis, rd, firstFrame, frameCount) == kPhraseOk)
        }

        for each in [phrase, cached, note, cachedNote] {
            #expect(PhraseSetPitch(each, [330], 1) == kPhraseOk)
        }
        let tension = 0.8
        #expect(synthesize(phrase, tension: tension).elementsEqual(synthesize(cached, tension: tension)))
        #expect(synthesize(note, tension: tension).elementsEqual(synthesize(cachedNote, tension: tension)))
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

    @Test func gainAtEndOfPartialSource() {
        var recording = Recording()
        recording.samples.removeLast(100)
        recording.samples[recording.samples.count - 1] = -0.8
        var segment = Self.segment(at: 0)
        segment.cutoff = 0
        segment.normalize = 100
        var range = PhraseRange()
        recording.withSource(frames: 18..<150) { source in
            #expect(PhraseFindRange(&source, &segment, &range) == kPhraseOk)
            let weight = Float(1 / (1 + exp(-5.0)))
            #expect(range.gain == Float(0.5 / Double(0.8 * weight + source.peak * (1 - weight))))
        }
        recording.samples[recording.samples.count - 1] = .nan
        recording.withSource(frames: 18..<150) { source in
            #expect(PhraseFindRange(&source, &segment, &range) == kPhraseFailed)
        }
    }

    // MARK: Curves

    private enum Kind: CaseIterable { case plain, harmonic, note }

    /// Two segments, or a note, before the pitch.
    private func unpitched(_ kind: Kind, gender: Double = 0.5, breathiness: Double = 0.5) throws -> OpaquePointer {
        let harmonics = kind == .harmonic
        let recording = Recording(hop: harmonics ? 220 : 441)
        let phrase = try #require(PhraseCreate(Int32(recording.hop), harmonics ? 1 : 0))
        var segment = Self.segment(at: 0)
        (segment.gender, segment.breathiness) = (gender, breathiness)
        if kind == .note {
            recording.withSource { source in
                var range = PhraseRange()
                #expect(PhraseFindRange(&source, &segment, &range) == kPhraseOk)
                var analysis = [Float](repeating: 0, count: Int(PhraseAnalysisSize(&source, &range)))
                #expect(PhraseAnalyze(&source, &range, &analysis) == kPhraseOk)
                #expect(PhraseSetNote(phrase, &source, &segment, &range, analysis, 0, 60) == kPhraseOk)
            }
        } else {
            for position in [0.0, 500] {
                segment.position = position
                #expect(add(segment, of: recording, to: phrase, harmonics: harmonics).result == kPhraseOk)
            }
        }
        return phrase
    }

    private func setCurves(_ phrase: OpaquePointer, gender: [Double]? = nil, breathiness: [Double]? = nil, tension: [Double]? = nil,
                           voicing: [Double]? = nil) -> PhraseResult {
        let given = [gender, breathiness, tension, voicing]
        let copies = given.map { values in
            values.map { values in
                let copy = UnsafeMutableBufferPointer<Double>.allocate(capacity: values.count)
                _ = copy.initialize(from: values)
                return copy
            }
        }
        defer { copies.forEach { $0?.deallocate() } }
        let pointers = copies.map { $0.flatMap { UnsafePointer($0.baseAddress) } }
        var curves = PhraseCurves(gender: pointers[0], breathiness: pointers[1], tension: pointers[2], voicing: pointers[3])
        return PhraseSetCurves(phrase, &curves, Int32(given.compactMap { $0?.count }.max() ?? 0))
    }

    private func isClose(_ a: [Float], _ b: [Float]) -> Bool {
        a.count == b.count && zip(a, b).allSatisfy { abs($0 - $1) < 1e-5 }
    }

    @Test(arguments: Kind.allCases) private func curvesOfZero(kind: Kind) throws {
        let without = try unpitched(kind, gender: 0.7, breathiness: 0.3), with = try unpitched(kind, gender: 0.7, breathiness: 0.3)
        let empty = try unpitched(kind, gender: 0.7, breathiness: 0.3)
        defer { [without, with, empty].forEach(PhraseFree) }
        #expect(setCurves(with, gender: [0], breathiness: [0], tension: [0], voicing: [0]) == kPhraseOk)
        #expect(setCurves(empty, gender: [], voicing: []) == kPhraseOk)
        for each in [without, with, empty] { #expect(PhraseSetPitch(each, [220], 1) == kPhraseOk) }
        for tension in [0.5, 0.8] {
            let expected = synthesize(without, tension: tension)
            #expect(synthesize(with, tension: tension) == expected)
            #expect(synthesize(empty, tension: tension) == expected)
        }
    }

    @Test func mixedTension() throws {
        let plain = try unpitched(.plain), mixed = try unpitched(.plain)
        defer { [plain, mixed].forEach(PhraseFree) }
        let half = Int(PhraseFrameCount(mixed)) / 2
        // Values within half a step of neutral round to the same unit gains.
        #expect(setCurves(mixed, tension: [Double](repeating: 0.001, count: half) + [0.25]) == kPhraseOk)
        for each in [plain, mixed] { #expect(PhraseSetPitch(each, [220], 1) == kPhraseOk) }
        let neutral = synthesize(plain), changed = synthesize(plain, tension: 0.75)
        let audio = synthesize(mixed)
        let left = half * 441 - 2048, right = half * 441 + 2048
        #expect(audio[..<left] == neutral[..<left])
        #expect(audio[right...] == changed[right...])
        #expect(audio != neutral)
    }

    @Test(arguments: Kind.allCases) private func constantCurves(kind: Kind) throws {
        let plain = try unpitched(kind)
        let gender = (try unpitched(kind, gender: 0.75), try unpitched(kind))
        let breathiness = (try unpitched(kind, breathiness: 0.75), try unpitched(kind))
        let tension = try unpitched(kind), most = try unpitched(kind)
        let all = [plain, gender.0, gender.1, breathiness.0, breathiness.1, tension, most]
        defer { all.forEach(PhraseFree) }
        #expect(setCurves(gender.1, gender: [0.25]) == kPhraseOk)
        #expect(setCurves(breathiness.1, breathiness: [0.25]) == kPhraseOk)
        #expect(setCurves(tension, tension: [0.25]) == kPhraseOk)
        #expect(setCurves(most, tension: [7]) == kPhraseOk)
        for each in all { #expect(PhraseSetPitch(each, [220], 1) == kPhraseOk) }
        let unchanged = synthesize(plain)
        for (expected, phrase) in [gender, breathiness] {
            let audio = synthesize(phrase)
            #expect(isClose(audio, synthesize(expected)))
            #expect(!isClose(audio, unchanged))
        }
        #expect(isClose(synthesize(tension), synthesize(plain, tension: 0.75)))
        #expect(!isClose(synthesize(tension), unchanged))
        #expect(isClose(synthesize(most), synthesize(plain, tension: 1)), "kept from 0 to 1")
    }

    @Test(arguments: Kind.allCases) private func voicingCurve(kind: Kind) throws {
        let without = try unpitched(kind), with = try unpitched(kind)
        defer { [without, with].forEach(PhraseFree) }
        let half = Int(PhraseFrameCount(with)) / 2
        #expect(setCurves(with, voicing: [Double](repeating: 0, count: half) + [-1]) == kPhraseOk)
        for each in [without, with] { #expect(PhraseSetPitch(each, [220], 1) == kPhraseOk) }
        let expected = synthesize(without), audio = synthesize(with)
        // A pulse reaches half a transform to each side.
        let middle = half * (kind == .harmonic ? 220 : 441)
        #expect(audio[..<(middle - 1500)] == expected[..<(middle - 1500)])
        #expect(peak(Array(audio[(middle + 1500)...])) < 0.5 * peak(Array(expected[(middle + 1500)...])))
    }

    @Test(arguments: Kind.allCases) private func curvesBeforeOrAfterPitch(kind: Kind) throws {
        let phrases = [try unpitched(kind), try unpitched(kind)]
        defer { phrases.forEach(PhraseFree) }
        let ramp = (0..<Int(PhraseFrameCount(phrases[0]))).map { 0.004 * Double($0) }
        let set = { self.setCurves($0, gender: ramp, breathiness: ramp, tension: ramp, voicing: ramp.map { -$0 }) }
        #expect(set(phrases[0]) == kPhraseOk)
        for each in phrases { #expect(PhraseSetPitch(each, [220], 1) == kPhraseOk) }
        #expect(set(phrases[1]) == kPhraseOk)
        #expect(synthesize(phrases[0]) == synthesize(phrases[1]))
    }

    @Test func badCurves() throws {
        let phrase = try unpitched(.plain), without = try unpitched(.plain)
        defer { [phrase, without].forEach(PhraseFree) }
        var none = PhraseCurves()
        #expect(PhraseSetCurves(nil, &none, 0) == kPhraseFailed)
        #expect(PhraseSetCurves(phrase, nil, 0) == kPhraseFailed)
        #expect(PhraseSetCurves(phrase, &none, -1) == kPhraseFailed)
        for bad in [Double.nan, .infinity, -.infinity] {
            #expect(setCurves(phrase, gender: [0.1, bad]) == kPhraseFailed)
            #expect(setCurves(phrase, breathiness: [bad, 0.1]) == kPhraseFailed)
            #expect(setCurves(phrase, gender: [0.1], tension: [bad]) == kPhraseFailed)
            #expect(setCurves(phrase, gender: [0.1], voicing: [bad]) == kPhraseFailed)
        }
        #expect(synthesize(phrase) == synthesize(without), "nothing has changed")
        #expect(add(Self.segment(at: 700), of: Recording(), to: phrase).result == kPhraseOk, "nor is it closed")
        #expect(setCurves(phrase, gender: [0.1]) == kPhraseOk)
        #expect(setCurves(phrase, gender: [0.1]) == kPhraseFailed, "only once")
        #expect(add(Self.segment(at: 700), of: Recording(), to: phrase).result == kPhraseFailed, "nothing after it")

        let note = try #require(PhraseCreate(441, 0))
        defer { PhraseFree(note) }
        #expect(PhraseSetCurves(note, &none, 0) == kPhraseOk)
        Recording().withSource { source in
            var segment = Self.segment(at: 0), range = PhraseRange()
            #expect(PhraseFindRange(&source, &segment, &range) == kPhraseOk)
            var analysis = [Float](repeating: 0, count: Int(PhraseAnalysisSize(&source, &range)))
            #expect(PhraseAnalyze(&source, &range, &analysis) == kPhraseOk)
            #expect(PhraseSetNote(note, &source, &segment, &range, analysis, 0, 60) == kPhraseFailed)
        }
    }

    // MARK: Compared with OpenUtau

    /// 40 harmonics of 220 Hz, which get louder with time.
    private static func voice(count: Int, brightness: Double) -> [Float] {
        (0..<count).map { i in
            let t = Double(i) / 44100
            var sum = 0.0
            for k in 1...40 { sum += pow(Double(k), -(2 - brightness * t)) * sin(2 * .pi * 220 * Double(k) * t + Double(k * k)) }
            return Float(0.2 * sum)
        }
    }

    /// For each piece, the level of the samples and that of their differences, which are mostly high frequencies.
    private func areLevels(_ samples: [Float], _ expected: [(Double, Double)], size: Int) -> Bool {
        samples.count / size == expected.count && expected.enumerated().allSatisfy { index, expected in
            var sum = 0.0, differences = 0.0
            for i in (index * size)..<((index + 1) * size) {
                sum += Double(samples[i]) * Double(samples[i])
                if i > 0 { differences += pow(Double(samples[i]) - Double(samples[i - 1]), 2) }
            }
            let levels = ((sum / Double(size)).squareRoot(), (differences / Double(size)).squareRoot())
            return abs(levels.0 - expected.0) < 5e-6 && abs(levels.1 - expected.1) < 5e-6
        }
    }

    @Test func continuousNoiseKeepsSourceRows() {
        let frames = 16, bins = 1025
        var f0 = [Double](repeating: 220, count: frames)
        var spectrum = (0..<(frames * bins)).map { 0.01 / Double(1 + $0 % bins) }
        var harmonic = spectrum.map { $0 * 0.75 }
        var ap = (0..<(frames * bins)).map { 0.05 + Double($0 % bins) / 2000 }
        let originals = [f0, spectrum, harmonic, ap]
        var stretch = (0..<frames).map { $0.isMultiple(of: 3) ? 0.8 : 1.2 }
        var gender = [Double](repeating: 0.5, count: frames)
        var tension = [Double](repeating: 0.5, count: frames)
        var breathiness = [Double](repeating: 0.5, count: frames)
        var voicing = [Double](repeating: 1, count: frames)
        let count = WorldSynthesisSampleCount(Int32(frames), 220.0 * 1000 / 44100, 44100)
        func render() -> [Double] {
            var output = [Double](repeating: 0, count: Int(count))
            let written = WorldSynthesisContinuousNoise(&f0, Int32(frames), &spectrum, &harmonic, &ap, &stretch,
                                                       2048, 220, 44100, 1234, &output, &gender, &tension, &breathiness, &voicing)
            #expect(written == count)
            #expect([f0, spectrum, harmonic, ap].elementsEqual(originals))
            return output
        }

        let neutral = render()
        gender[1] = 0.65
        gender[7] = 0.35
        let shifted = render()
        #expect(shifted.allSatisfy { $0.isFinite })
        #expect(!shifted.elementsEqual(neutral))
        #expect(render().elementsEqual(shifted))
    }

    /// The numbers are from `PhraseSynthV2.SynthContinuousNoise` of OpenUtau 0fe7964, with these samples and harmonics.
    @Test func tensionOfHarmonics() throws {
        let harmonics = Self.voice(count: 66_150, brightness: 0.8)
        let samples = harmonics.enumerated().map { i, value in Float(Double(value) + 0.01 * sin(Double(i * i % 1009))) }
        let f0 = [Double](repeating: 220, count: 301)
        var segment = Self.segment(at: 0)
        (segment.cutoff, segment.modulation) = (-800, 0)

        func sung(gender: Double = 0, tension: [Double]) throws -> [Float] {
            let phrase = try #require(PhraseCreate(220, 1))
            defer { PhraseFree(phrase) }
            samples.withUnsafeBufferPointer { samples in
                harmonics.withUnsafeBufferPointer { harmonics in
                    f0.withUnsafeBufferPointer { f0 in
                        var source = PhraseSource(samples: samples.baseAddress, harmonics: harmonics.baseAddress, f0: f0.baseAddress,
                                                  average_f0: 220, hop_size: 220, first_frame: 0, sample_count: Int32(samples.count),
                                                  frame_count: 301, total_samples: Int32(samples.count), total_frames: 301,
                                                  peak: samples.lazy.map(abs).max()!)
                        var range = PhraseRange()
                        #expect(PhraseFindRange(&source, &segment, &range) == kPhraseOk)
                        var analysis = [Float](repeating: 0, count: Int(PhraseAnalysisSize(&source, &range)))
                        #expect(PhraseAnalyze(&source, &range, &analysis) == kPhraseOk)
                        #expect(PhraseAdd(phrase, &source, &segment, &range, analysis) == kPhraseOk)
                    }
                }
            }
            #expect(PhraseFrameCount(phrase) == 121)
            #expect(setCurves(phrase, gender: tension.map { _ in gender }, tension: tension) == kPhraseOk)
            #expect(PhraseSetPitch(phrase, [330], 1) == kPhraseOk)
            return synthesize(phrase)
        }
        #expect(areLevels(try sung(tension: [0]), [
            (0.128198, 0.014128), (0.151836, 0.016752), (0.155252, 0.017463), (0.159493, 0.017946), (0.162776, 0.018837),
        ], size: 4410))
        #expect(areLevels(try sung(tension: [-0.5]), [
            (0.122005, 0.013375), (0.144914, 0.015635), (0.147676, 0.015925), (0.150672, 0.015885), (0.152398, 0.015947),
        ], size: 4410))
        #expect(areLevels(try sung(tension: [0.5]), [
            (0.152575, 0.021151), (0.182297, 0.027584), (0.189192, 0.032319), (0.198416, 0.038141), (0.208743, 0.046280),
        ], size: 4410))
        #expect(areLevels(try sung(gender: 0.2, tension: (0..<121).map { 0.5 * Double($0) / 120 }), [
            (0.066087, 0.011216), (0.082259, 0.013498), (0.090191, 0.014715), (0.100820, 0.017152), (0.114428, 0.022243),
        ], size: 4410))
    }

    /// Whatever the pitch, and for tension far out of its range.
    @Test func tensionAtAnyPitch() throws {
        let phrase = try unpitched(.harmonic, gender: 0.9)
        defer { PhraseFree(phrase) }
        // Only a few frames of the high ones, which take long.
        let pitches = [Double](repeating: 71.1, count: 40) + [19000, 19000, 11000, 11000, 3000, 3000, 799, 801]
        #expect(PhraseSetPitch(phrase, pitches, Int32(pitches.count)) == kPhraseOk)
        #expect(self.pitches(phrase).contains { $0 > 18000 })
        for tension in [-1e9, 0.5001, 1e9] { #expect(synthesize(phrase, tension: tension).allSatisfy { $0.isFinite }) }
    }

    private func blend(_ a: [Float], _ b: [Float], _ ratios: [Float]) -> [Float]? {
        var output = [Float](repeating: .nan, count: max(a.count, b.count))
        let result = PhraseBlend(a, Int32(a.count), b, Int32(b.count), ratios, Int32(ratios.count), &output)
        if result != kPhraseOk { #expect(result == kPhraseFailed && output.allSatisfy { $0.isNaN }, "left alone") }
        return result == kPhraseOk ? output : nil
    }

    /// The numbers are from `CrossSynthDSP.StftBlend` of OpenUtau 0fe7964.
    @Test func blending() throws {
        let a = Self.voice(count: 11025, brightness: 0), b = Self.voice(count: 12000, brightness: 4)
        #expect(areLevels(try #require(blend(a, b, [0.5])), [
            (0.099771, 0.003991), (0.124355, 0.004985), (0.123194, 0.005217), (0.125976, 0.005548),
            (0.124941, 0.005888), (0.127755, 0.006405), (0.128251, 0.006970), (0.079877, 0.005196),
        ], size: 1500))
        #expect(areLevels(try #require(blend(a, b, (0..<20).map { Float($0) / 19 })), [
            (0.140366, 0.006465), (0.125419, 0.004823), (0.122516, 0.004960), (0.125634, 0.005422),
            (0.125810, 0.006322), (0.131525, 0.008535), (0.139841, 0.014018), (0.096251, 0.014922),
        ], size: 1500))
        let late = try #require(blend(a, b, [Float](repeating: 0, count: 12) + [0.25]))
        #expect(areLevels(late, [
            (0.145974, 0.006651), (0.148086, 0.005637), (0.146073, 0.005625), (0.148190, 0.005659),
            (0.137574, 0.005427), (0.125216, 0.005323), (0.124576, 0.005417), (0.076733, 0.004079),
        ], size: 1500))
        #expect(zip(late, a).dropFirst(10).prefix(6000).allSatisfy { abs($0 - $1) < 1e-6 }, "as it is where the ratio is 0")
    }

    @Test func blendingNothing() {
        let a = Self.voice(count: 5000, brightness: 0), b = Self.voice(count: 4000, brightness: 4)
        let padded = b + [Float](repeating: 0, count: 1000)
        #expect(blend(a, b, []) == a && blend(a, b, [0]) == a && blend(a, b, [0.009, -7]) == a)
        #expect(blend(a, b, [1]) == padded && blend(a, b, [0.991, 7]) == padded && blend(b, a, [0]) == padded)
        #expect(blend([], [], [0.5]) == [])
        #expect(blend(a, [], [0.5])?.allSatisfy { $0.isFinite } == true)
        #expect(blend([], a, [0.5])?.allSatisfy { $0 == 0 } == true, "there are no phases")
        #expect(PhraseBlend(nil, 0, nil, 0, nil, 0, nil) == kPhraseOk)
    }

    @Test(arguments: [1, 2, 100, 1536, 1537, 2047, 2048, 2049, 2559, 2560, 3000]) func blendingLittle(count: Int) throws {
        let voice = Self.voice(count: 3000, brightness: 0), a = Array(voice.prefix(count))
        for other in [1, count, 3000] {
            for (first, second) in [(a, Array(voice.prefix(other))), (Array(voice.prefix(other)), a)] {
                #expect(blend(first, second, [0.5])?.allSatisfy { $0.isFinite && abs($0) < 1 } == true)
            }
        }
        // With itself, it only gets quieter.
        let same = try #require(blend(a, a, [0.5]))
        #expect(count < 1000 || peak(same) > 0.5 * peak(a))
    }

    @Test func blendingInPlace() throws {
        let a = Self.voice(count: 5000, brightness: 0), b = Self.voice(count: 4000, brightness: 4)
        for ratios: [Float] in [[0], [0.5], [1]] {
            let expected = try #require(blend(a, b, ratios)), reversed = try #require(blend(b, a, ratios))
            for (isFirst, expected) in [(true, expected), (false, reversed)] {
                var place = a
                place.withUnsafeMutableBufferPointer { place in
                    let place = place.baseAddress!
                    #expect((isFirst ? PhraseBlend(place, 5000, b, 4000, ratios, 1, place) : PhraseBlend(b, 4000, place, 5000, ratios, 1, place)) == kPhraseOk)
                }
                #expect(place == expected)
            }
        }
    }

    @Test func badBlending() {
        let a = Self.voice(count: 5000, brightness: 0)
        for bad in [Float.nan, .infinity, -.infinity] {
            var broken = a
            broken[4999] = bad
            for ratio: Float in [0, 0.5, 1] { #expect(blend(broken, a, [ratio]) == nil && blend(a, broken, [ratio]) == nil) }
            #expect(blend(a, a, [0.5, bad]) == nil)
        }
        let loud = [Float](repeating: .greatestFiniteMagnitude, count: 5000)
        #expect(blend(loud, a, [0.5]) != nil)
        var output = a
        #expect(PhraseBlend(a, -1, a, 5000, [0.5], 1, &output) == kPhraseFailed)
        #expect(PhraseBlend(a, 5000, a, -1, [0.5], 1, &output) == kPhraseFailed)
        #expect(PhraseBlend(a, 5000, a, 5000, [0.5], -1, &output) == kPhraseFailed)
        #expect(PhraseBlend(nil, 5000, a, 5000, [0.5], 1, &output) == kPhraseFailed)
        #expect(PhraseBlend(a, 5000, nil, 5000, [0.5], 1, &output) == kPhraseFailed)
        #expect(PhraseBlend(a, 5000, a, 5000, nil, 1, &output) == kPhraseFailed)
        #expect(PhraseBlend(a, 5000, a, 5000, [0.5], 1, nil) == kPhraseFailed)
        #expect(output == a)
    }

    @Test func gains() {
        func applied(_ gains: [Float], _ ends: [Int32], to samples: [Float] = [Float](repeating: 2, count: 8)) -> [Float]? {
            var samples = samples
            let before = samples
            let result = PhraseApplyGains(&samples, Int32(samples.count), gains, ends, Int32(gains.count))
            if result != kPhraseOk { #expect(result == kPhraseFailed && samples == before) }
            return result == kPhraseOk ? samples : nil
        }
        // From 0 to 1 in four samples, from 1 to 0.5 in two, then 0.5.
        #expect(applied([0, 1, 0.5], [4, 6, 7]) == [0, 0.5, 1, 1.5, 2, 1.5, 1, 1])
        #expect(applied([0, 1, 0.5], [4, 6, .max]) == [0, 0.5, 1, 1.5, 2, 1.5, 1, 1])
        #expect(applied([0, 1, 3], [8, 100, .max]) == [0, 0.25, 0.5, 0.75, 1, 1.25, 1.5, 1.75])
        #expect(applied([9, 9, 0, 1], [.min, -1, 4, 4]) == [0, 0.5, 1, 1.5, 2, 2, 2, 2], "before the audio")
        #expect(applied([0.5], [0]) == [Float](repeating: 1, count: 8))
        #expect(applied([], []) == [Float](repeating: 2, count: 8))
        #expect(applied([1], [5], to: []) == [])

        #expect(applied([1, .nan], [4, 8]) == nil)
        #expect(applied([.infinity, 1], [4, 8]) == nil)
        #expect(applied([0, 1, 0], [4, 3, 8]) == nil)
        var samples: [Float] = [2]
        #expect(PhraseApplyGains(&samples, -1, [0], [1], 1) == kPhraseFailed)
        #expect(PhraseApplyGains(&samples, 1, [0], [1], -1) == kPhraseFailed)
        #expect(PhraseApplyGains(nil, 1, [0], [1], 1) == kPhraseFailed)
        #expect(PhraseApplyGains(&samples, 1, nil, [1], 1) == kPhraseFailed)
        #expect(PhraseApplyGains(&samples, 1, [0], nil, 1) == kPhraseFailed)
        #expect(samples == [2])
        #expect(PhraseApplyGains(nil, 0, nil, nil, 0) == kPhraseOk)
    }

    @Test func direct() {
        let recording = [Float](repeating: 0.5, count: 44100)
        // 10 ms up, 80 ms at 2, 10 ms down.
        let envelope = [(0.0, 0.0), (10, 2), (10, 2), (90, 2), (100, 0)].map { PhraseEnvelopePoint(x: $0.0, y: $0.1) }
        func apply(offset: Double = 100, cutoff: Double = -200, position: Double = 50, count: Int = 8820,
                   envelope: [PhraseEnvelopePoint] = envelope) -> (PhraseResult, [Float]) {
            var samples = [Float](repeating: 0.25, count: count)
            let result = PhraseApplyDirect(&samples, Int32(count), recording, 44100, offset, cutoff, position, envelope, Int32(envelope.count))
            return (result, samples)
        }
        let (result, samples) = apply()
        #expect(result == kPhraseOk)
        #expect(samples[2204] == 0.25 && samples[2205] == 0 && abs(samples[2205 + 220] - 0.4989) < 0.001)
        #expect(samples[2205 + 2000] == 1 && abs(samples[2205 + 4200] - 0.4762) < 0.001 && samples[2205 + 4411] == 0.25)
        // The part of the recording is shorter than the envelope.
        #expect(apply(cutoff: -20).1[2205 + 881] == 1 && apply(cutoff: -20).1[2205 + 882] == 0.25)
        #expect(apply(cutoff: 880).1[2205 + 881] == 1 && apply(cutoff: 880).1[2205 + 883] == 0.25)
        #expect(apply(cutoff: 900).0 == kPhraseEmpty && apply(offset: 1e9).0 == kPhraseEmpty)
        #expect(apply(position: -20).1[0] == 1 && apply(position: 1e9).1.allSatisfy { $0 == 0.25 } && apply(count: 0).0 == kPhraseOk)
        #expect(apply(offset: .nan).0 == kPhraseFailed && apply(envelope: envelope.reversed()).0 == kPhraseFailed)
        #expect(apply(offset: -1e9, cutoff: -1e9, position: -1e9).0 == kPhraseOk)
    }
}
