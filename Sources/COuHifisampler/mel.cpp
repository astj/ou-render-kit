// Ported from OpenUtau's Classic/Hifisampler/HifiMelSpectrogram.cs and HifiDsp.cs, which are ported from hifisampler's
// util/wav2mel.py (https://github.com/openhachimi/hifisampler), licensed under the Apache License 2.0; see LICENSE in this
// folder. That one is from SingingVocoders (https://github.com/openvpi/SingingVocoders, MIT), and its mel bands follow
// librosa (https://github.com/librosa/librosa, ISC); see THIRD_PARTY_NOTICES.md.
// Modified: translated from Python to C# for OpenUtau, from C# to Swift for autau, and from Swift to C++. Can read a part of
// a recording.
#include "mel.h"

#include <optional>

#include "fourier.h"
#include "numbers.h"

namespace ou {
namespace {

/// The weights of the bins that count for a band.
struct Band {
    int64_t start = 0;
    std::vector<double> weights;
};

/// As librosa.filters.mel has them, with the scale and norm of Slaney.
std::vector<Band> makeBands() {
    const double lowest = 40, highest = 16000, edge = 1000, linear = 200.0 / 3;
    const double step = std::log(6.4) / 27;
    const auto mel = [&](double hz) { return hz >= edge ? edge / linear + std::log(hz / edge) / step : hz / linear; };
    const auto hz = [&](double mel) { return mel >= edge / linear ? edge * std::exp(step * (mel - edge / linear)) : linear * mel; };
    std::vector<double> edges(kBands + 2);
    for (int64_t i = 0; i < kBands + 2; i++) {
        edges[i] = hz(mel(lowest) + (mel(highest) - mel(lowest)) * static_cast<double>(i) / static_cast<double>(kBands + 1));
    }
    const double binHz = kSampleRate / static_cast<double>(kFftSize);
    std::vector<Band> bands(kBands);
    for (int64_t band = 0; band < kBands; band++) {
        const double low = edges[band], middle = edges[band + 1], high = edges[band + 2];
        for (int64_t k = 0; k <= kFftSize / 2; k++) {
            const double frequency = static_cast<double>(k) * binHz;
            const auto weight = static_cast<float>(std::max(0.0, std::min((frequency - low) / (middle - low), (high - frequency) / (high - middle))));
            const double value = static_cast<float>(static_cast<double>(weight) * (2 / (high - low)));
            if (!(value > 0)) continue;
            if (bands[band].weights.empty()) bands[band].start = k;
            bands[band].weights.push_back(value);
        }
    }
    return bands;
}

}  // namespace

std::vector<double> hann(int64_t count) {
    std::vector<double> window(count);
    for (int64_t i = 0; i < count; i++) window[i] = 0.5 - 0.5 * std::cos(2 * kPi * static_cast<double>(i) / static_cast<double>(count));
    return window;
}

std::vector<float> melSpectrogram(const Recording &recording, int64_t firstFrame, int64_t frames,
                                  const std::function<double(int64_t)> &keyShift) {
    static const std::vector<Band> bands = makeBands();
    // Only of the size last used: a changing shift can go through thousands.
    int64_t size = 0;
    std::vector<double> window;
    std::optional<RealTransform> transform;
    double scale = 1;
    std::vector<double> values, magnitudes, work[2];
    std::vector<float> result;
    result.reserve(frames * kBands);
    for (int64_t frame = firstFrame; frame < firstFrame + frames; frame++) {
        const int64_t next = toNearest(static_cast<double>(kFftSize) * std::pow(2.0, keyShift(frame) / 12));
        if (next != size) {
            size = next;
            window = hann(size);
            transform.emplace(size);
            // Magnitudes stay the same with a window of another size.
            scale = static_cast<double>(kFftSize) / static_cast<double>(size);
            values.resize(size);
        }
        const int64_t start = frame * kOriginHop - (size - kOriginHop) / 2;
        for (int64_t i = 0; i < size; i++) values[i] = static_cast<double>(recording.at(reflected(start + i, recording.length))) * window[i];
        transform->magnitudes(values, magnitudes, work);
        for (const Band &band : bands) {
            double sum = 0;
            const int64_t count = std::min<int64_t>(band.weights.size(), static_cast<int64_t>(magnitudes.size()) - band.start);
            for (int64_t k = 0; k < count; k++) sum += band.weights[k] * magnitudes[band.start + k] * scale;
            result.push_back(std::log(std::max(static_cast<float>(sum), 1e-9f)));
        }
    }
    return result;
}

}  // namespace ou
