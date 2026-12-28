// Ported from OpenUtau (MIT, Copyright (c) 2014 StAkira): StftBlend of SignalChain/CrossSynthDSP.cs. Modified: takes the phases
// of the first audio as they are, where OpenUtau adds up their steps in 32 bits and drifts off, and gives audio shorter than a
// frame one of its own.
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <vector>

#include "attempt.h"
#include "cphrase.h"
#include "world/fft.h"

// Every step is rounded on its own, on any processor.
#if defined(__clang__)
#pragma STDC FP_CONTRACT OFF
#endif

namespace {

constexpr int64_t kSize = 2048, kHop = kPhraseBlendHop, kHalf = kSize / 2;
constexpr double kSmallest = 1e-8;

/// The spectrum of real values, and back, with memory of its own.
class Transform {
public:
    double values[kSize];
    fft_complex bins[kHalf + 1];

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
    double magnitude(int64_t bin) const { return std::hypot(bins[bin][0], bins[bin][1]); }

private:
    fft_plan forward_, backward_;
};

struct Audio {
    const float *samples;
    int64_t count;

    double at(int64_t i) const { return i < count ? static_cast<double>(samples[i]) : 0; }
    bool isFinite() const {
        return std::all_of(samples, samples + count, [](float value) { return std::isfinite(value); });
    }
    /// With silence up to `length`. `output` can be where the samples are.
    void copy(float *output, int64_t length) const {
        if (output != samples) std::copy_n(samples, count, output);
        std::fill(output + count, output + length, 0.0f);
    }
};

/// In a straight line when one of them is close to silence, and otherwise in one of decibels.
double blended(double a, double b, double ratio) {
    const double linear = a * (1 - ratio) + b * ratio;
    const double geometric = std::exp(std::log(a + kSmallest) * (1 - ratio) + std::log(b + kSmallest) * ratio);
    return linear + std::min(1.0, std::min(a, b) / 0.01) * (geometric - linear);
}

}  // namespace

PhraseResult PhraseBlend(const float *a, int32_t a_count, const float *b, int32_t b_count, const float *ratios, int32_t ratio_count,
                         float *output) {
    if (a_count < 0 || b_count < 0 || ratio_count < 0 || (!a && a_count > 0) || (!b && b_count > 0) || (!ratios && ratio_count > 0)) {
        return kPhraseFailed;
    }
    const Audio first = {a, a_count}, second = {b, b_count};
    const int64_t length = std::max(a_count, b_count);
    if (!first.isFinite() || !second.isFinite() || !std::all_of(ratios, ratios + ratio_count, [](float ratio) { return std::isfinite(ratio); })) {
        return kPhraseFailed;
    }
    if (length == 0) return kPhraseOk;
    if (!output) return kPhraseFailed;
    if (std::all_of(ratios, ratios + ratio_count, [](float ratio) { return ratio < 0.01f; })) {
        first.copy(output, length);
        return kPhraseOk;
    }
    if (std::all_of(ratios, ratios + ratio_count, [](float ratio) { return ratio > 0.99f; })) {
        second.copy(output, length);
        return kPhraseOk;
    }

    std::vector<double> sum, weight;
    if (!ou::attempt([&] {
            sum.resize(length);
            weight.resize(length);
            std::vector<double> window(kSize), magnitudes(kHalf + 1);
            for (int64_t i = 0; i < kSize; i++) window[i] = 0.5 * (1 - std::cos(2 * 3.14159265358979323846 * static_cast<double>(i) / kSize));
            Transform transform;
            const auto analyze = [&](const Audio &audio, int64_t start) {
                for (int64_t i = 0; i < kSize; i++) transform.values[i] = audio.at(start + i) * window[i];
                transform.forward();
            };
            const int64_t frames = length < kSize ? 1 : (length - kSize) / kHop + 1;
            for (int64_t frame = 0; frame < frames; frame++) {
                const int64_t start = frame * kHop, count = std::min(kSize, length - start);
                const double ratio = std::min(std::max(static_cast<double>(ratios[std::min<int64_t>(frame, ratio_count - 1)]), 0.0), 1.0);
                const bool isKept = ratio < 0.005;
                if (!isKept) {
                    analyze(second, start);
                    for (int64_t k = 0; k <= kHalf; k++) magnitudes[k] = transform.magnitude(k);
                    analyze(first, start);
                    for (int64_t k = 0; k <= kHalf; k++) {
                        const double magnitude = transform.magnitude(k);
                        // What is silent in the first stays so: it has no phase to give.
                        const double gain = blended(magnitude, magnitudes[k], ratio) / std::max(magnitude, 0.001);
                        transform.bins[k][0] *= gain;
                        transform.bins[k][1] *= gain;
                    }
                    transform.backward();
                }
                for (int64_t i = 0; i < count; i++) {
                    const double square = window[i] * window[i];
                    // What was blended has the window in it once more, which makes it 1.6 dB quieter. So it is in OpenUtau.
                    sum[start + i] += (isKept ? first.at(start + i) : transform.values[i] / kSize) * square;
                    weight[start + i] += square;
                }
            }
        })) {
        return kPhraseFailed;
    }
    for (int64_t i = 0; i < length; i++) {
        sum[i] = weight[i] > kSmallest ? sum[i] / weight[i] : 0;
        if (!(std::fabs(sum[i]) <= FLT_MAX)) return kPhraseFailed;
    }
    std::transform(sum.begin(), sum.end(), output, [](double value) { return static_cast<float>(value); });
    return kPhraseOk;
}
