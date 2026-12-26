// Ported from OpenUtau (MIT, Copyright (c) 2014 StAkira): Classic/SharpWavtoolCoalesce.cs
#include <array>
#include <vector>

#include "coalesce.h"
#include "numbers.h"

namespace ou {
namespace {

constexpr int kSize = 512;
constexpr int kBins = kSize / 2 + 1;
constexpr int kBands = 36;

struct Complex {
    float re, im;
};

/// What all spectra share.
struct Tables {
    struct Weight {
        int band, bin;
        float weight;
    };

    std::array<float, kSize> window;
    std::array<int, kSize> reversed;
    std::array<Complex, kSize / 2> roots;
    /// Of the mel bands.
    std::vector<Weight> weights;
    std::array<float, kBands> bands{};
    std::array<float, kBins> bins{};

    Tables() {
        for (int i = 0; i < kSize; i++) {
            window[i] = static_cast<float>(0.5 * (1 - std::cos(2 * kPi * static_cast<double>(i) / kSize)));
            int result = 0;
            for (int bit = 1; bit < kSize; bit *= 2) result = 2 * result + (i & bit ? 1 : 0);
            reversed[i] = result;
        }
        for (int k = 0; k < kSize / 2; k++) {
            const double angle = 2 * kPi * static_cast<double>(k) / kSize;
            roots[k] = {static_cast<float>(std::cos(angle)), static_cast<float>(std::sin(angle))};
        }
        const double low = 2595 * std::log10(1.0 + 60.0 / 700), high = 2595 * std::log10(1.0 + 18000.0 / 700);
        std::array<double, kBands + 2> points;
        for (int m = 0; m < kBands + 2; m++) {
            const double mel = low + (high - low) * static_cast<double>(m) / (kBands + 1);
            points[m] = 700 * (std::pow(10.0, mel / 2595) - 1) * kSize / kSampleRate;
        }
        for (int m = 0; m < kBands; m++) {
            const double left = points[m], center = points[m + 1], right = points[m + 2];
            for (int k = 0; k < kBins; k++) {
                const auto weight = static_cast<float>(std::min((k - left) / (center - left), (right - k) / (right - center)));
                if (!(weight > 0)) continue;
                weights.push_back({m, k, weight});
                bands[m] += weight;
                bins[k] += weight;
            }
        }
    }
};

const Tables &tables() {
    static const Tables tables;
    return tables;
}

/// One frame, which keeps its phase and energy while its envelope goes towards another one.
class Spectrum {
public:
    using Envelope = std::array<float, kBins>;

    std::array<float, kSize> frame;
    std::array<float, kBands> mel;

    /// Returns whether there is enough to work with.
    bool analyze() {
        const Tables &t = tables();
        for (int i = 0; i < kSize; i++) values_[i] = {frame[i], 0};
        transform(false);
        energy_ = 0;
        std::array<float, kBins> magnitude;
        for (int k = 0; k < kBins; k++) {
            const float power = values_[k].re * values_[k].re + values_[k].im * values_[k].im;
            energy_ += power;
            magnitude[k] = std::sqrt(power);
        }
        mel.fill(0);
        for (const auto &w : t.weights) mel[w.band] += w.weight * magnitude[w.bin];
        float sum = 0;
        for (int m = 0; m < kBands; m++) {
            mel[m] /= std::max(1e-6f, t.bands[m]);
            sum += mel[m];
        }
        const float mean = sum / kBands;
        if (!(mean >= 1e-4f) || !(energy_ > 1e-12f)) return false;
        for (float &value : mel) value /= mean;
        return true;
    }

    static Envelope envelope(const std::array<float, kBands> &mel) {
        const Tables &t = tables();
        Envelope result{};
        for (const auto &w : t.weights) result[w.bin] += w.weight * mel[w.band];
        for (int k = 0; k < kBins; k++) {
            const float weight = t.bins[k];
            result[k] = weight > 1e-6f ? result[k] / weight : mel[k < kSize / 4 ? 0 : kBands - 1];
        }
        return result;
    }

    void apply(const Envelope &target) {
        const Envelope current = envelope(mel);
        float after = 0;
        for (int k = 0; k < kBins; k++) {
            const float gain = clamp((target[k] + 1e-6f) / (current[k] + 1e-6f), 0.55f, 1.55f);
            values_[k] = {values_[k].re * gain, values_[k].im * gain};
            after += values_[k].re * values_[k].re + values_[k].im * values_[k].im;
        }
        const float scale = after > 1e-12f ? std::sqrt(energy_ / after) : 1;
        for (int k = 0; k < kBins; k++) values_[k] = {values_[k].re * scale, values_[k].im * scale};
        values_[0].im = 0;
        values_[kSize / 2].im = 0;
        for (int k = 1; k < kSize / 2; k++) values_[kSize - k] = {values_[k].re, -values_[k].im};
        transform(true);
        for (int i = 0; i < kSize; i++) frame[i] = values_[i].re / kSize;
    }

private:
    std::array<Complex, kSize> values_;
    float energy_ = 0;

    void transform(bool inverse) {
        const Tables &t = tables();
        for (int i = 0; i < kSize; i++) {
            if (i < t.reversed[i]) std::swap(values_[i], values_[t.reversed[i]]);
        }
        for (int half = 1; half < kSize; half *= 2) {
            const int step = kSize / (2 * half);
            for (int start = 0; start < kSize; start += 2 * half) {
                for (int j = 0; j < half; j++) {
                    const Complex root = t.roots[j * step];
                    const float im = inverse ? root.im : -root.im;
                    const Complex a = values_[start + j], b = values_[start + j + half];
                    const Complex product = {root.re * b.re - im * b.im, root.re * b.im + im * b.re};
                    values_[start + j] = {a.re + product.re, a.im + product.im};
                    values_[start + j + half] = {a.re - product.re, a.im - product.im};
                }
            }
        }
    }
};

}  // namespace

void morph(float *output, float *note, int64_t count) {
    if (period(output, std::min<int64_t>(count, 3528), 0.50) == 0 || period(note, std::min<int64_t>(count, 3528), 0.55) == 0) return;

    const Tables &t = tables();
    Spectrum a, b;
    std::vector<Complex> sum(count);
    std::vector<float> weights(count);
    for (int64_t offset = -kSize / 2; offset < count; offset += kSize / 4) {
        const int64_t from = std::max<int64_t>(0, -offset), to = std::min<int64_t>(kSize, count - offset);
        for (int64_t n = 0; n < kSize; n++) {
            const bool inside = n >= from && n < to;
            a.frame[n] = inside ? output[offset + n] * t.window[n] : 0;
            b.frame[n] = inside ? note[offset + n] * t.window[n] : 0;
        }
        // Quiet frames stay as they are.
        if (a.analyze() && b.analyze()) {
            const float x = std::min(1.0f, static_cast<float>(offset + kSize / 2) / static_cast<float>(count));
            const float alpha = 0.5f * (1 - std::cos(static_cast<float>(kPi) * x));
            std::array<float, kBands> blend;
            for (int m = 0; m < kBands; m++) {
                const float left = std::log(a.mel[m] + 1e-6f), right = std::log(b.mel[m] + 1e-6f);
                blend[m] = std::exp((1 - alpha) * left + alpha * right);
            }
            const Spectrum::Envelope target = Spectrum::envelope(blend);
            a.apply(target);
            b.apply(target);
        }
        for (int64_t n = from; n < to; n++) {
            const float w = t.window[n];
            sum[offset + n].re += a.frame[n] * w;
            sum[offset + n].im += b.frame[n] * w;
            weights[offset + n] += w * w;
        }
    }
    for (int64_t i = 0; i < count; i++) {
        if (!(weights[i] > 1e-6f)) continue;
        output[i] = sum[i].re / weights[i];
        note[i] = sum[i].im / weights[i];
    }
}

}  // namespace ou
