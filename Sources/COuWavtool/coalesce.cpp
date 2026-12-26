// Ported from OpenUtau (MIT, Copyright (c) 2014 StAkira): Classic/SharpWavtoolCoalesce.cs
#include "coalesce.h"

#include "numbers.h"

namespace ou {
namespace {

constexpr float kAudible = 1e-4f;

/// Where the point is, within the samples from `low` to `high`.
int64_t position(const OuEnvelopePoint &point, int64_t low, int64_t high) { return clamp(toNearest(point.x), low, high); }

/// A sample between two parts of the envelope belongs to the later one.
std::vector<float> envelope(const OuEnvelopePoint *points, int64_t count) {
    std::vector<float> curve(count);
    for (int p = 0; p < 4; p++) {
        const OuEnvelopePoint left = points[p], right = points[p + 1];
        const int64_t lower = std::max<int64_t>(0, toInteger(std::floor(left.x)));
        const int64_t upper = std::min(count, toInteger(std::ceil(right.x)));
        const float span = right.x - left.x;
        for (int64_t i = lower; i < upper; i++) {
            const float t = span > 1e-5f ? clamp((static_cast<float>(i) - left.x) / span, 0.0f, 1.0f) : 1;
            curve[i] = left.y + (right.y - left.y) * t;
        }
    }
    // Whatever the last point says.
    for (int64_t i = clamp<int64_t>(toInteger(std::floor(points[4].x)), 0, count); i < count; i++) curve[i] = 0;
    return curve;
}

double energy(const float *samples, int64_t count) {
    double sum = 0;
    for (int64_t i = 0; i < count; i++) sum += static_cast<double>(samples[i]) * static_cast<double>(samples[i]);
    return sum;
}

/// The samples from `from` to `to` with the envelope, read `shift` further on.
std::vector<float> shaped(const float *samples, int64_t count, const std::vector<float> &curve, int64_t from, int64_t to,
                          int64_t shift, const OuEnvelopePoint *points) {
    std::vector<float> note(to - from);
    const auto size = static_cast<int64_t>(note.size());
    int64_t first = size, end = 0;
    for (int64_t i = 0; i < size; i++) {
        const float gain = curve[from + i];
        note[i] = samples[from + i + shift] * gain;
        if (gain > kAudible) {
            first = std::min(first, i);
            end = i + 1;
        }
    }
    // Half a millisecond of fade where the envelope has none, or was cut off.
    const int64_t length = std::min<int64_t>(22, (end - first) / 2);
    if (length <= 0) return note;
    const bool attack = points[1].x - points[0].x <= 1;
    const bool release = points[4].x - points[3].x <= 1 || from + end + std::max<int64_t>(0, shift) >= count;
    for (int64_t i = 0; i < length; i++) {
        const auto weight = static_cast<float>(0.5 * (1 - std::cos(kPi * (static_cast<double>(i) + 0.5) / static_cast<double>(length))));
        if (attack) note[first + i] *= weight;
        if (release) note[end - 1 - i] *= weight;
    }
    return note;
}

/// Mixes the fade louder where the two sides cancel each other out. Only for a note that gets louder.
void compensate(float *output, float *note, int64_t length) {
    const double early = energy(note, length / 2);
    const double late = energy(note + length / 2, length - length / 2);
    if (!(early <= 0.75 * late) || !(early + late > 1e-10) || !(energy(output, length) > 1e-10)) return;

    // In blocks of about 8 milliseconds, and in between by their middles.
    struct Block {
        double center, coherence;
    };
    const int64_t count = clamp<int64_t>(length / 352, 1, 24);
    std::vector<Block> blocks(count);
    for (int64_t k = 0; k < count; k++) {
        const int64_t from = k * length / count, to = (k + 1) * length / count;
        double aa = 0, bb = 0, ab = 0;
        for (int64_t i = from; i < to; i++) {
            const double a = output[i], b = note[i];
            aa += a * a;
            bb += b * b;
            ab += a * b;
        }
        double coherence = 1;
        if (aa > 1e-12 && bb > 1e-12) {
            const double balance = 2 * std::sqrt(aa * bb) / (aa + bb);
            const double rho = clamp(ab / std::sqrt(aa * bb), -0.2, 1.0);
            coherence -= clamp(balance * (1 - rho), 0.0, 1.2);
        }
        blocks[k] = {0.5 * static_cast<double>(from + to - 1), coherence};
    }
    int64_t k = 0;
    for (int64_t i = 0; i < length; i++) {
        const auto x = static_cast<double>(i);
        while (k + 1 < count && x > blocks[k + 1].center) k++;
        const Block left = blocks[k], right = blocks[std::min(count - 1, k + 1)];
        const double fraction = clamp((x - left.center) / std::max(1.0, right.center - left.center), 0.0, 1.0);
        const double coherence = left.coherence + fraction * (right.coherence - left.coherence);
        const double t = x / static_cast<double>(length);
        const double power = std::max(0.45, 1 - 2 * t * (1 - t) * (1 - coherence));
        output[i] = (output[i] + note[i]) * static_cast<float>(1 / std::sqrt(power));
        note[i] = 0;
    }
}

/// Filters forward and backward with one pole at 600 Hz, and takes the mean away. Returns the energy.
double pulse(const float *samples, std::vector<double> &buffer) {
    const double dt = 1.0 / 44100;
    const double alpha = dt / (1 / (2 * kPi * 600) + dt);
    const auto count = static_cast<int64_t>(buffer.size());
    double y = samples[0];
    buffer[0] = y;
    for (int64_t i = 1; i < count; i++) {
        y += alpha * (static_cast<double>(samples[i]) - y);
        buffer[i] = y;
    }
    for (int64_t i = count - 2; i >= 0; i--) {
        y += alpha * (buffer[i] - y);
        buffer[i] = y;
    }
    double sum = 0;
    for (double value : buffer) sum += value;
    const double mean = sum / static_cast<double>(count);
    double energy = 0;
    for (double &value : buffer) {
        value -= mean;
        energy += value * value;
    }
    return energy;
}

}  // namespace

void Coalesce::add(const OuWavtoolNote &item, const float *samples, int64_t count, std::vector<float> &output) {
    const int64_t origin = item.offset;
    const int64_t skip = clamp<int64_t>(item.skip, 0, count);
    const OuEnvelopePoint *points = item.envelope;
    const int64_t start = std::max<int64_t>(0, origin + skip);
    int64_t end = origin + count;
    if (end <= start) return;

    const std::vector<float> curve = envelope(points, count);
    int64_t activeStart = 0, activeEnd = count;
    while (activeStart < count && !(curve[activeStart] > kAudible)) activeStart++;
    while (activeEnd > 0 && !(curve[activeEnd - 1] > kAudible)) activeEnd--;
    if (activeStart < count) {
        activeStart = std::max<int64_t>(0, activeStart - 1);
        activeEnd = std::min(count, activeEnd + 1);
    } else {
        activeStart = position(points[0], 0, count);
        activeEnd = position(points[4], activeStart, count);
    }
    const auto size = static_cast<int64_t>(output.size());
    const int64_t overlapStart = std::max(start, origin + activeStart);
    const int64_t overlapEnd = std::min({size, previousActiveEnd_, origin + activeEnd, end});
    int64_t shift = 0;
    if (overlapStart < overlapEnd) {
        const int64_t lag = phaseLag(output.data() + overlapStart, overlapEnd - overlapStart, samples, count, overlapStart - origin);
        if (lag != 0) {
            shift = clamp(lag, -skip, count - skip - 1);
            end -= std::max<int64_t>(0, shift);
            if (end <= start) return;
        }
    }

    std::vector<float> note = shaped(samples, count, curve, start - origin, end - origin, shift, points);
    const int64_t limit = std::min(overlapEnd, end);
    if (limit > overlapStart) {
        const int64_t left = origin + position(points[0], overlapStart - origin, limit - origin);
        const int64_t right = origin + position(points[1], left - origin, limit - origin);
        const int64_t fade = right - left;
        if (points[0].y < 0.6f * std::max(points[1].y, 1e-6f)) {
            if (left >= previousFadeEnd_ && fade >= 256) morph(output.data() + left, note.data() + (left - start), fade);
            if (fade >= 16) compensate(output.data() + left, note.data() + (left - start), fade);
        }
        if (fade > 0) previousFadeEnd_ = std::max(previousFadeEnd_, right);
    }
    if (size < end) output.resize(end);
    for (size_t i = 0; i < note.size(); i++) output[start + i] += note[i];
    previousActiveEnd_ = std::max<int64_t>(0, origin + activeEnd);
}

void Coalesce::softClip(std::vector<float> &samples) {
    const float threshold = 0.95f;
    const double knee = 32767.0 / 32768 - static_cast<double>(threshold);
    for (float &sample : samples) {
        if (!std::isfinite(sample)) {
            sample = 0;
        } else if (std::abs(sample) > threshold) {
            const double excess = static_cast<double>(std::abs(sample) - threshold) / knee;
            sample = std::copysign(static_cast<float>(static_cast<double>(threshold) + knee * std::tanh(excess)), sample);
        }
    }
}

int64_t phaseLag(const float *overlap, int64_t overlapCount, const float *samples, int64_t count, int64_t start) {
    // Up to 80 milliseconds of the overlap.
    const int64_t length = std::min<int64_t>({overlapCount, count - start, 3528});
    if (length < 80) return 0;
    // Neither where a sound starts, nor for consonants without a voice.
    const int64_t quarter = length / 4;
    double energies[3];
    for (int i = 0; i < 3; i++) energies[i] = energy(samples + start + quarter * (i + 1), quarter);
    const double peak = std::max({energies[0], energies[1], energies[2]});
    if (peak > 1e-8 && std::any_of(energies, energies + 3, [&](double e) { return e < 0.12 * peak; })) return 0;
    if (period(overlap, std::min(overlapCount, std::max<int64_t>(80, length * 3 / 4)), 0.55) == 0) return 0;
    const int64_t next = period(samples + start, length, 0.62);
    if (next == 0) return 0;

    // Half a period in both directions, or more ahead when there is not enough before.
    const int64_t bound = std::min<int64_t>(next / 2, 353);
    const int64_t lower = std::max(-bound, -start);
    const int64_t upper = std::min<int64_t>({2 * bound + lower, 441, count - start - length});
    const int64_t width = clamp<int64_t>(length * 5 / 7, 80, 1544);
    const int64_t inset = length / 2 - width / 2;
    std::vector<double> a(width), b(width);
    const double ea = pulse(overlap + inset, a);
    if (!(ea > 1e-12)) return 0;

    const auto correlation = [&](int64_t lag) {
        const double eb = pulse(samples + start + inset + lag, b);
        const double norm = std::sqrt(ea * eb);
        if (!(norm > 1e-12)) return 0.0;
        double dot = 0;
        for (int64_t i = 0; i < width; i++) dot += a[i] * b[i];
        return dot / norm;
    };
    struct Match {
        int64_t lag = 0;
        double correlation = -1;
    };
    const auto best = [&](int64_t from, int64_t to, int64_t step) {
        Match result;
        double bestScore = -INFINITY;
        for (int64_t lag = from; lag <= to; lag += step) {
            const double value = correlation(lag);
            const double score = value - 0.012 * (static_cast<double>(std::abs(lag)) / static_cast<double>(next));
            if (score > bestScore) {
                bestScore = score;
                result = {lag, value};
            }
        }
        return result;
    };
    const int64_t coarse = best(lower, upper, 2).lag;
    const Match fine = best(std::max(lower, coarse - 2), std::min(upper, coarse + 2), 1);
    return fine.correlation > 0.4 && fine.correlation - correlation(0) > 0.015 ? fine.lag : 0;
}

int64_t period(const float *samples, int64_t length, double threshold) {
    if (length < 80) return 0;
    double sum = 0;
    for (int64_t i = 0; i < length; i++) sum += static_cast<double>(samples[i]);
    const double mean = sum / static_cast<double>(length);
    std::vector<double> signal(length);
    double total = 0;
    int64_t crossings = 0;
    for (int64_t i = 0; i < length; i++) {
        signal[i] = static_cast<double>(samples[i]) - mean;
        total += signal[i] * signal[i];
        if (i > 0 && (signal[i - 1] >= 0) != (signal[i] >= 0)) crossings++;
    }
    if (!(std::sqrt(total / static_cast<double>(length)) >= 1e-3) || crossings * 4 > length - 1) return 0;

    // The autocorrelation for 50 to 1100 Hz.
    const int64_t shortest = 40, step = 4;
    const int64_t longest = std::min<int64_t>(length / 2, 882);
    const int64_t span = std::min<int64_t>(length - longest, 1102);
    const auto correlation = [&](int64_t lag) {
        double dot = 0, ea = 0, eb = 0;
        for (int64_t i = 0; i < span; i++) {
            const double a = signal[i], b = signal[i + lag];
            dot += a * b;
            ea += a * a;
            eb += b * b;
        }
        const double norm = std::sqrt(ea * eb);
        return norm > 1e-12 ? dot / norm : 0.0;
    };
    std::vector<double> coarse;
    for (int64_t lag = shortest; lag <= longest; lag += step) coarse.push_back(correlation(lag));
    const auto highest = std::max_element(coarse.begin(), coarse.end());
    const double peak = *highest;
    if (!(peak >= threshold * 0.92)) return 0;
    // The first strong peak after the correlation has gone down once.
    const double cutoff = std::max(peak * 0.85, threshold * 0.92);
    auto chosen = static_cast<int64_t>(highest - coarse.begin());
    bool passedDip = coarse[0] < cutoff;
    for (size_t i = 0; i < coarse.size(); i++) {
        const double value = coarse[i];
        if (value < 0.40 || (i > 0 && value > coarse[i - 1])) passedDip = true;
        if (passedDip && value >= cutoff && (i == 0 || value >= coarse[i - 1]) && (i + 1 == coarse.size() || value >= coarse[i + 1])) {
            chosen = static_cast<int64_t>(i);
            break;
        }
    }
    const int64_t center = shortest + step * chosen;
    double best = -1;
    int64_t result = center;
    for (int64_t lag = std::max(shortest, center - step); lag <= std::min(longest, center + step); lag++) {
        const double value = correlation(lag);
        if (value > best) {
            best = value;
            result = lag;
        }
    }
    return best >= threshold ? result : 0;
}

}  // namespace ou
