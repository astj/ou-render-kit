// Ported from OpenUtau's Classic/Hifisampler/HifiRdTension.cs and HifiDsp.cs, which are in the place of what hifisampler
// (https://github.com/openhachimi/hifisampler) does, licensed under the Apache License 2.0; see LICENSE in this folder.
// Modified: translated from C# to Swift for autau, and from Swift to C++. Reads the level of a harmonic no
// further than one bin from the loudest one. Can work on a part of a recording.
#include "tension.h"

#include <optional>

#include "fourier.h"
#include "glottal.h"
#include "mel.h"
#include "numbers.h"

namespace ou {
namespace {

constexpr int64_t kHalf = kFftSize / 2;
constexpr double kBinHz = kSampleRate / static_cast<double>(kFftSize);

/// Between the harmonics, which count from 0 here. The first one stays as it is.
/// - Parameter gains: their logarithms.
double gainAt(double harmonic, const std::vector<double> &gains) {
    if (!(harmonic > 0) || gains.empty()) return 1;
    if (!(harmonic < static_cast<double>(gains.size() - 1))) return std::exp(gains.back());
    const auto index = static_cast<int64_t>(harmonic);
    return std::exp(gains[index] + (gains[index + 1] - gains[index]) * (harmonic - static_cast<double>(index)));
}

/// The magnitude of each harmonic of `f0`, between the bins.
std::vector<double> harmonicPeaks(const std::vector<double> &magnitudes, double f0) {
    const double width = 0.3 * f0 / kBinHz;
    const auto count = static_cast<double>(magnitudes.size());
    std::vector<double> peaks;
    const int64_t harmonics = toInteger(kHighestFit / f0);
    for (int64_t harmonic = 0; harmonic < harmonics; harmonic++) {
        const double center = static_cast<double>(harmonic + 1) * f0 / kBinHz;
        const int64_t low = toInteger(std::max(1.0, center - width)), high = toInteger(std::min(count - 2, center + width));
        if (low > high) break;
        int64_t best = low;
        for (int64_t k = low; k <= high; k++) {
            if (magnitudes[k] > magnitudes[best]) best = k;
        }
        const double a = std::log(magnitudes[best - 1] + 1e-12), b = std::log(magnitudes[best] + 1e-12), c = std::log(magnitudes[best + 1] + 1e-12);
        const double curvature = a - 2 * b + c;
        // The loudest bin can be at an edge, on a slope without a peak. Stay beside it.
        const double offset = curvature < 0 ? clamp(0.5 * (a - c) / curvature, -1.0, 1.0) : 0;
        peaks.push_back(std::exp(b - 0.25 * (a - c) * offset));
    }
    return peaks;
}

}  // namespace

double usablePitch(double hz) { return hz >= 5 ? std::min(hz, 13000.0) : 5; }

std::vector<float> applyTension(const Recording &harmonic, const PitchTrack &f0, const std::function<double(int64_t)> &tension,
                                const std::function<double(int64_t)> &target) {
    // Silence fills up the last frame.
    const int64_t length = (harmonic.length + kTensionHop - 1) / kTensionHop * kTensionHop;
    std::vector<float> result(harmonic.count);
    if (harmonic.count == 0) return result;
    // The frames that have any of the samples.
    const int64_t begin = std::max<int64_t>(0, (harmonic.start - kHalf) / kTensionHop);
    const int64_t end = std::min(length / kTensionHop, (harmonic.start + harmonic.count + kHalf) / kTensionHop) + 1;
    const std::vector<double> window = hann(kFftSize);
    const FourierTransform transform(kFftSize);
    std::vector<double> real(kFftSize), imaginary(kFftSize);

    const auto analyze = [&](int64_t frame) {
        for (int64_t i = 0; i < kFftSize; i++) {
            real[i] = static_cast<double>(harmonic.at(reflected(frame * kTensionHop - kHalf + i, length))) * window[i];
        }
        std::fill(imaginary.begin(), imaginary.end(), 0);
        transform.forward(real.data(), imaginary.data());
    };

    std::vector<std::optional<double>> measured(end - begin);
    std::vector<double> magnitudes(kHalf + 1);
    for (int64_t frame = begin; frame < end; frame++) {
        const double pitch = f0.at(frame);
        if (!(pitch > 0)) continue;
        analyze(frame);
        for (int64_t k = 0; k <= kHalf; k++) magnitudes[k] = std::hypot(real[k], imaginary[k]);
        const std::vector<double> peaks = harmonicPeaks(magnitudes, pitch);
        if (peaks.size() >= 2) measured[frame - begin] = fitRd(peaks, pitch);
    }
    // Over 20 milliseconds.
    const std::vector<double> rd = smoothRd(measured, toNearest(0.02 * kSampleRate / static_cast<double>(kTensionHop)));

    std::vector<double> sum(harmonic.count), weight(harmonic.count);
    for (int64_t frame = begin; frame < end; frame++) {
        analyze(frame);
        const double amount = measured[frame - begin] ? tension(frame * kTensionHop) : 0;
        if (!(std::abs(amount) < 1e-9)) {
            const double pitch = usablePitch(target(frame * kTensionHop));
            std::vector<double> gains = tensionGains(rd[frame - begin], amount, pitch);
            for (double &gain : gains) gain = std::log(std::max(gain, 1e-9));
            for (int64_t k = 0; k <= kHalf; k++) {
                const double gain = gainAt(static_cast<double>(k) * kBinHz / pitch - 1, gains);
                real[k] *= gain;
                imaginary[k] *= gain;
            }
        }
        // The rest follows from the output being real.
        imaginary[0] = 0;
        imaginary[kHalf] = 0;
        for (int64_t k = 1; k < kHalf; k++) {
            real[kFftSize - k] = real[k];
            imaginary[kFftSize - k] = -imaginary[k];
        }
        transform.inverse(real.data(), imaginary.data());
        const int64_t start = frame * kTensionHop - kHalf - harmonic.start;
        for (int64_t i = std::max<int64_t>(0, -start); i < std::min(kFftSize, harmonic.count - start); i++) {
            sum[start + i] += real[i] * window[i];
            weight[start + i] += window[i] * window[i];
        }
    }
    for (int64_t i = 0; i < harmonic.count; i++) result[i] = weight[i] > 1e-11 ? static_cast<float>(sum[i] / weight[i]) : 0;
    return result;
}

}  // namespace ou
