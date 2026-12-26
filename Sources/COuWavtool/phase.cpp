// Ported from OpenUtau (MIT, Copyright (c) 2014 StAkira): Classic/SharpWavtool.cs
// The filter is based on NWaves (MIT, Copyright (c) 2017 Tim): IirPeak and ZiFilter.ZeroPhase
#include "phase.h"

#include <array>
#include <vector>

#include "numbers.h"

namespace ou {
namespace {

constexpr int64_t kWindow = 880;

/// A filter that lets the frequency through (Q = 5), once in either direction so that nothing moves. Six samples are
/// mirrored around both ends, and each direction starts as if the first value had been there forever.
std::vector<float> filtered(const float *input, int64_t count, double frequency) {
    const double omega = 2 * (frequency / kSampleRate) * kPi;
    const double gain = 1 / (1 + std::tan(omega / 10));
    const auto b = static_cast<float>(1 - gain);
    const auto a1 = static_cast<float>(-2 * std::cos(omega) * gain);
    const auto a2 = static_cast<float>(2 * gain - 1);
    float first = static_cast<float>((gain - 1) * static_cast<double>(2 * input[0] - input[6]));
    float second = first;
    const auto process = [&](float x) {
        const float y = b * x + first;
        first = second - a1 * y;
        second = -b * x - a2 * y;
        return y;
    };
    for (int i = 6; i >= 1; i--) process(2 * input[0] - input[i]);
    std::vector<float> output(count);
    for (int64_t i = 0; i < count; i++) output[i] = process(input[i]);
    const int64_t last = count - 1;
    std::array<float, 6> edge;
    for (int i = 0; i < 6; i++) edge[i] = process(2 * input[last] - input[last - 1 - i]);
    first = static_cast<float>((gain - 1) * static_cast<double>(edge[5]));
    second = first;
    for (int i = 5; i >= 0; i--) process(edge[i]);
    for (int64_t i = last; i >= 0; i--) output[i] = process(output[i]);
    return output;
}

}  // namespace

PhaseWindow::PhaseWindow(const OuWavtoolNote &note, int side, int64_t count) {
    const OuEnvelopePoint *points = note.envelope + (side == 0 ? 0 : 3);
    const float center = (points[0].x + points[1].x) * 0.5f;
    start = std::max<int64_t>(0, toInteger(center) - kWindow / 2);
    middle = start + std::min(kWindow, std::max<int64_t>(0, count - start)) / 2;
}

std::optional<double> PhaseWindow::phase(const float *samples, int64_t count, int64_t offset, double frequency) const {
    const int64_t end = std::min(count, start + kWindow);
    if (end - start <= 6 || !(frequency > 0) || !(frequency < kSampleRate / 2)) return std::nullopt;
    const std::vector<float> window = filtered(samples + start, end - start, frequency);
    if (!(*std::max_element(window.begin(), window.end()) <= 10)) return std::nullopt;

    // The peaks on both sides of the middle.
    const auto isPeak = [&](int64_t i) { return window[i] >= window[i - 1] && window[i] >= window[i + 1]; };
    const auto size = static_cast<int64_t>(window.size());
    int64_t left = size / 2 - 1;
    while (left >= 1 && !isPeak(left)) left--;
    left = std::max<int64_t>(0, left);
    int64_t right = size / 2;
    while (right < size - 1 && !isPeak(right)) right++;
    if (right >= size - 1) return std::nullopt;
    if (!(std::abs(frequency - kSampleRate / static_cast<double>(right - left)) <= frequency * 0.25)) return std::nullopt;
    const double cycles = (static_cast<double>(offset + start) + static_cast<double>(left + right) * 0.5) / kSampleRate * frequency;
    return 2 * kPi * (std::nearbyint(cycles) - cycles);
}

int64_t PhaseAlignment::shift(const OuWavtoolNote &note, const float *samples, int64_t count) {
    const std::optional<double> previous = tail_;
    const double frequency = note.frequencies[0];
    // Where they are does not depend on how long the audio is.
    tail_ = PhaseWindow(note, 1, count).phase(samples, count, note.offset, note.frequencies[1]);
    std::optional<double> current;
    if (previous) current = PhaseWindow(note, 0, count).phase(samples, count, note.offset, frequency);
    if (!current) {
        correction_ = 0;
        return 0;
    }
    const double angle = static_cast<double>(correction_) * 2 * kPi / kSampleRate * frequency;
    double difference = std::fmod(*current - (*previous - angle), 2 * kPi);
    if (difference < 0) difference += 2 * kPi;
    if (difference > kPi) difference -= 2 * kPi;
    correction_ = toInteger(difference / 2 / kPi * kSampleRate / frequency);
    return correction_;
}

}  // namespace ou
