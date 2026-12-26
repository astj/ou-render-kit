// Ported from OpenUtau (MIT, Copyright (c) 2014 StAkira): Analysis/Hnsep.cs
#include "cseparation.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <vector>

#include "world/fft.h"

// Every step is rounded on its own, on any processor.
#if defined(__clang__)
#pragma STDC FP_CONTRACT OFF
#endif

namespace {

constexpr int64_t kSize = 2048, kHalf = kSize / 2, kBins = kSeparationBins, kHop = 512;
/// The network takes multiples of this many frames.
constexpr int64_t kFrameStep = 32;
/// What a piece has besides its own samples, on both sides.
constexpr int64_t kContext = 44 * kHop;
constexpr int64_t kShortestPiece = 3 * kContext;
constexpr int64_t kLongestRecording = 3600 * 44100;

/// Transforms of real values, with memory of their own.
class Transform {
public:
    double values[kSize];
    fft_complex bins[kBins];

    Transform() : forward_(fft_plan_dft_r2c_1d(kSize, values, bins, FFT_ESTIMATE)), backward_(fft_plan_dft_c2r_1d(kSize, bins, values, FFT_ESTIMATE)) {}
    ~Transform() {
        fft_destroy_plan(forward_);
        fft_destroy_plan(backward_);
    }
    Transform(const Transform &) = delete;
    Transform &operator=(const Transform &) = delete;

    void forward() { fft_execute(forward_); }
    /// Without the scale.
    void backward() { fft_execute(backward_); }

private:
    fft_plan forward_, backward_;
};

std::vector<double> hann() {
    std::vector<double> window(kSize);
    for (int64_t i = 0; i < kSize; i++) window[i] = 0.5 - 0.5 * std::cos(2 * 3.14159265358979323846 * static_cast<double>(i) / kSize);
    return window;
}

/// Returns false when memory runs out. Where there are no exceptions, the program ends then.
template <typename Body>
bool attempt(Body body) {
#if defined(__cpp_exceptions)
    try {
        body();
    } catch (...) {
        return false;
    }
#else
    body();
#endif
    return true;
}

bool areFinite(const float *values, int64_t count) {
    return std::all_of(values, values + count, [](float value) { return std::isfinite(value); });
}

struct Piece {
    /// The samples it gets, and those it is for. The others are context.
    int64_t from, to, begin, end;
    int64_t frames;
    /// Of its samples in the signal that the frames are of, which starts and ends with silence.
    int64_t start;

    Piece(int64_t from, int64_t to, int64_t begin, int64_t end) : from(from), to(to), begin(begin), end(end) {
        // Silence around the samples fills up the last of the network's steps.
        const int64_t count = to - from, segment = kFrameStep * kHop, content = count + kHop;
        const int64_t padding = segment * ((content - 1) / segment + 1) - content;
        frames = 1 + (count + padding) / kHop;
        start = kHalf + padding / 2 / kHop * kHop;
    }
};

}  // namespace

struct Separation {
    std::vector<float> samples, harmonic;
    std::vector<Piece> pieces;
    std::vector<double> window = hann();
    /// Of the current piece, laid out as for the network, which sees it rounded. The mask is applied to this one.
    std::vector<double> exact;
    std::vector<float> spectrum;
    int32_t current = -1;
    Transform transform;

    void analyze(const Piece &piece);
    void synthesize(const Piece &piece, const float *mask);
};

void Separation::analyze(const Piece &piece) {
    exact.resize(2 * kBins * piece.frames);
    spectrum.resize(exact.size());
    for (int64_t frame = 0; frame < piece.frames; frame++) {
        // Where the frame starts, in the recording.
        const int64_t start = piece.from + frame * kHop - piece.start;
        for (int64_t i = 0; i < kSize; i++) {
            const int64_t at = start + i;
            transform.values[i] = at >= piece.from && at < piece.to ? static_cast<double>(samples[at]) * window[i] : 0;
        }
        transform.forward();
        for (int64_t k = 0; k < kBins; k++) {
            for (int64_t part = 0; part < 2; part++) exact[(part * kBins + k) * piece.frames + frame] = transform.bins[k][part];
        }
    }
    for (size_t i = 0; i < exact.size(); i++) spectrum[i] = static_cast<float>(exact[i]);
}

void Separation::synthesize(const Piece &piece, const float *mask) {
    const int64_t count = piece.end - piece.begin;
    std::vector<double> sum(count), weight(count);
    for (int64_t frame = 0; frame < piece.frames; frame++) {
        for (int64_t k = 0; k < kBins; k++) {
            const int64_t re = k * piece.frames + frame, im = (kBins + k) * piece.frames + frame;
            const double a = mask[re], b = mask[im];
            transform.bins[k][0] = exact[re] * a - exact[im] * b;
            transform.bins[k][1] = exact[re] * b + exact[im] * a;
        }
        // The output is real.
        transform.bins[0][1] = 0;
        transform.bins[kHalf][1] = 0;
        transform.backward();
        const int64_t start = piece.from + frame * kHop - piece.start - piece.begin;
        for (int64_t i = std::max<int64_t>(0, -start); i < std::min(kSize, count - start); i++) {
            sum[start + i] += transform.values[i] / kSize * window[i];
            weight[start + i] += window[i] * window[i];
        }
    }
    for (int64_t i = 0; i < count; i++) harmonic[piece.begin + i] = weight[i] > 1e-11 ? static_cast<float>(sum[i] / weight[i]) : 0;
}

Separation *SeparationCreate(const float *samples, int32_t count, int32_t longest_piece) {
    if (count < 0 || count > kLongestRecording || !areFinite(samples, count)) return nullptr;
    std::unique_ptr<Separation> separation;
    const bool isMade = attempt([&] {
        separation = std::make_unique<Separation>();
        separation->samples.assign(samples, samples + count);
        separation->harmonic.resize(count);
        const int64_t longest = longest_piece <= 0 ? kLongestRecording : std::max<int64_t>(longest_piece, kShortestPiece);
        if (count > 0 && count <= longest) separation->pieces.emplace_back(0, count, 0, count);
        if (count <= longest) return;
        const int64_t step = (longest - 2 * kContext) / kHop * kHop;
        for (int64_t begin = 0; begin < count;) {
            const int64_t to = std::min<int64_t>(count, begin + step + kContext);
            const int64_t end = to == count ? to : begin + step;
            separation->pieces.emplace_back(std::max<int64_t>(0, begin - kContext), to, begin, end);
            begin = end;
        }
    });
    return isMade ? separation.release() : nullptr;
}

int32_t SeparationPieceCount(const Separation *separation) { return static_cast<int32_t>(separation->pieces.size()); }

int32_t SeparationFrameCount(const Separation *separation, int32_t piece) {
    if (piece < 0 || piece >= SeparationPieceCount(separation)) return 0;
    return static_cast<int32_t>(separation->pieces[piece].frames);
}

const float *SeparationSpectrum(Separation *separation, int32_t piece) {
    if (SeparationFrameCount(separation, piece) == 0) return nullptr;
    separation->current = -1;
    if (!attempt([&] { separation->analyze(separation->pieces[piece]); })) return nullptr;
    separation->current = piece;
    return separation->spectrum.data();
}

int32_t SeparationApplyMask(Separation *separation, int32_t piece, const float *mask, int32_t count) {
    if (piece < 0 || piece != separation->current || static_cast<size_t>(count) != separation->spectrum.size() || !areFinite(mask, count)) return 0;
    return attempt([&] { separation->synthesize(separation->pieces[piece], mask); });
}

const float *SeparationHarmonic(const Separation *separation) { return separation->harmonic.data(); }

void SeparationFree(Separation *separation) { delete separation; }
