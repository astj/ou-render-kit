import CSeparation
import Foundation
import Testing

struct SeparationTests {
    private static let voice = (0..<150_000).map { (i: Int) -> Float in
        let tone: Double = 0.3 * sin(2 * .pi * 220 * Double(i) / 44100)
        let noise: Double = 0.1 * sin(Double(i * i % 1009))
        return Float(tone + noise)
    }

    /// With the same mask for all of the spectrum, in the place of the network.
    private func harmonic(of samples: [Float], longestPiece: Int32 = 0, real: Float, imaginary: Float = 0) throws -> (samples: [Float], pieces: Int32) {
        let separation = try #require(SeparationCreate(samples, Int32(samples.count), longestPiece))
        defer { SeparationFree(separation) }
        let pieces = SeparationPieceCount(separation)
        for piece in 0..<pieces {
            let frames = Int(SeparationFrameCount(separation, piece))
            #expect(frames > 0 && frames % 32 == 0)
            let half = Int(kSeparationBins) * frames
            let mask = [Float](repeating: real, count: half) + [Float](repeating: imaginary, count: half)
            #expect(SeparationApplyMask(separation, piece, mask, Int32(mask.count)) == 0, "before the spectrum")
            _ = try #require(SeparationSpectrum(separation, piece))
            #expect(SeparationApplyMask(separation, piece, mask, Int32(mask.count - 1)) == 0)
            #expect(SeparationApplyMask(separation, piece, mask.map { _ in .nan }, Int32(mask.count)) == 0)
            #expect(SeparationApplyMask(separation, piece, mask, Int32(mask.count)) == 1)
        }
        return (Array(UnsafeBufferPointer(start: SeparationHarmonic(separation), count: samples.count)), pieces)
    }

    private func difference(_ a: some Sequence<Float>, _ b: some Sequence<Float>) -> Float { zip(a, b).map { abs($0 - $1) }.max() ?? 0 }

    @Test(arguments: [0, 1, 511, 512, 15872, 15873, 150_000]) func everythingIsHarmonic(count: Int) throws {
        let samples = Array(Self.voice.prefix(count))
        let result = try harmonic(of: samples, real: 1)
        #expect(result.pieces == (count == 0 ? 0 : 1))
        #expect(difference(result.samples, samples) < 1e-6)
    }

    @Test func masks() throws {
        #expect(difference(try harmonic(of: Self.voice, real: 0.5).samples, Self.voice.map { $0 / 2 }) < 1e-6)
        // Turned by a quarter, a sine is a cosine.
        let sine = (0..<20000).map { Float(sin(2 * .pi * 441 * Double($0) / 44100)) }
        let turned = try harmonic(of: sine, real: 0, imaginary: 1).samples
        #expect(difference(turned[5000..<15000], sine[5025..<15025]) < 1e-2)
    }

    @Test func pieces() throws {
        for longest: Int32 in [1, 67584, 100_000] {
            let result = try harmonic(of: Self.voice, longestPiece: longest, real: 1)
            #expect(result.pieces > 1)
            #expect(difference(result.samples, Self.voice) < 1e-6)
        }
    }

    @Test func spectrum() throws {
        // The peak of a tone, in the middle of the recording.
        let tone = (0..<50_000).map { Float(cos(2 * .pi * 100 * Double($0) / 2048)) }
        let separation = try #require(SeparationCreate(tone, 50_000, 0))
        defer { SeparationFree(separation) }
        let frames = Int(SeparationFrameCount(separation, 0))
        let spectrum = try #require(SeparationSpectrum(separation, 0))
        let power = (0..<Int(kSeparationBins)).map { k -> Float in
            let re = spectrum[k * frames + frames / 2], im = spectrum[(Int(kSeparationBins) + k) * frames + frames / 2]
            return re * re + im * im
        }
        #expect(power.firstIndex(of: power.max()!) == 100)
        // Half the sum of the window.
        #expect(abs(power[100].squareRoot() - 512) < 0.1)
    }

    @Test func badSamples() {
        #expect(SeparationCreate([0, .nan], 2, 0) == nil)
        #expect(SeparationCreate([0], -1, 0) == nil)
    }
}
