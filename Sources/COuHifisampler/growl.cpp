// Ported from OpenUtau's Classic/Hifisampler/HifiGrowl.cs and HifiDsp.cs, which are ported from hifisampler's
// util/growl.py (https://github.com/openhachimi/hifisampler), licensed under the Apache License 2.0; see LICENSE in this
// folder.
// Modified: translated from Python to C# for OpenUtau, and from C# to C++. Keeps the curve from 0 to 100.
#include "growl.h"

#include "numbers.h"

namespace ou {
namespace {

constexpr double kFrequency = 80, kBandLow = 400, kDriftLow = 20;
constexpr double kMostCents = 100;

double strengthAt(const std::vector<float> &curve, double step, int64_t sample) {
    const auto last = static_cast<int64_t>(curve.size()) - 1;
    double position = static_cast<double>(sample) / step;
    // A step can be so short that it is 0.
    position = position > 0 ? std::min(position, static_cast<double>(last)) : 0;
    const auto index = static_cast<int64_t>(position);
    double value = curve[index];
    if (index < last) value += static_cast<double>(curve[index + 1] - curve[index]) * (position - static_cast<double>(index));
    return value / 100;
}

/// Direct form II transposed, in place.
void filter(double b0, double b1, double b2, double a1, double a2, std::vector<double> &values) {
    double z1 = 0, z2 = 0;
    for (double &value : values) {
        const double in = value, out = b0 * in + z1;
        z1 = b1 * in - a1 * out + z2;
        z2 = b2 * in - a2 * out;
        value = out;
    }
}

/// A pair of poles of a high-pass after Butterworth, as scipy.signal.butter has it.
struct Section {
    double a1, a2;
    /// What it adds to the divisor of the gain.
    double divisor;
};

/// - Parameters:
///   - angle: of the pole of the analog prototype.
///   - warped: the corner, prepared for the bilinear transform.
Section section(double angle, double warped) {
    const double re = -warped * std::cos(angle), im = warped * std::sin(angle);
    const double divisor = (4 - re) * (4 - re) + im * im;
    const double x = ((4 + re) * (4 - re) - im * im) / divisor, y = 8 * im / divisor;
    return {-2 * x, x * x + y * y, divisor};
}

double warped(double hz) { return 4 * std::tan(kPi * (hz / (kSampleRate / 2)) / 2); }

/// Of order 2.
void highPass2(std::vector<double> &values, double hz) {
    const Section only = section(kPi / 4, warped(hz));
    const double gain = 16 / only.divisor;
    filter(gain, -2 * gain, gain, only.a1, only.a2, values);
}

/// Of order 4.
void highPass4(std::vector<double> &values, double hz) {
    const double corner = warped(hz);
    Section first = section(kPi / 8, corner), second = section(3 * kPi / 8, corner);
    // The poles nearest to the unit circle come last.
    if (second.a2 < first.a2) std::swap(first, second);
    const double gain = 256 / (first.divisor * second.divisor);
    filter(gain, -2 * gain, gain, first.a1, first.a2, values);
    filter(1, -2, 1, second.a1, second.a2, values);
}

}  // namespace

bool isGrowling(const std::vector<float> &curve, double step, int64_t count) {
    if (std::all_of(curve.begin(), curve.end(), [](float value) { return value == 0; })) return false;
    for (int64_t i = 0; i < count; i++) {
        if (strengthAt(curve, step, i) != 0) return true;
    }
    return false;
}

void applyGrowl(float *audio, const std::vector<float> &curve, double step, std::vector<double> &band, std::vector<double> &drift) {
    const auto count = static_cast<int64_t>(band.size());
    if (count == 0) return;
    for (int64_t i = 0; i < count; i++) band[i] = audio[i];
    highPass4(band, kBandLow);

    // How fast to read the band, by a square wave. What that adds up to is how far from its place to read.
    double sum = 0;
    for (int64_t i = 0; i < count; i++) {
        const double phase = 2 * kPi * kFrequency * (static_cast<double>(i) / kSampleRate);
        const double wave = std::fmod(phase, 2 * kPi) < kPi ? 1 : -1;
        drift[i] = std::pow(2.0, wave * strengthAt(curve, step, i) * kMostCents / 1200);
        sum += drift[i];
    }
    const double mean = sum / static_cast<double>(count), first = drift[0];
    double total = 0;
    for (int64_t i = 0; i < count; i++) {
        total += drift[i];
        drift[i] = total - first - static_cast<double>(i) * mean;
    }
    if (count > 100) highPass2(drift, kDriftLow);

    const auto modulated = [&](int64_t i) {
        const double position = clamp(static_cast<double>(i) + drift[i], 0.0, static_cast<double>(count - 1));
        const auto index = static_cast<int64_t>(position);
        const int64_t next = std::min(index + 1, count - 1);
        return band[index] + (band[next] - band[index]) * (position - static_cast<double>(index));
    };
    // As loud as before.
    double before = 0, after = 0;
    for (int64_t i = 0; i < count; i++) {
        const double value = modulated(i);
        before += band[i] * band[i];
        after += value * value;
    }
    const double rms = std::sqrt(after / static_cast<double>(count));
    const double gain = rms > 1e-10 ? std::sqrt(before / static_cast<double>(count)) / rms : 1;
    for (int64_t i = 0; i < count; i++) {
        audio[i] = static_cast<float>(static_cast<double>(audio[i]) - band[i] + modulated(i) * gain);
    }
}

}  // namespace ou
