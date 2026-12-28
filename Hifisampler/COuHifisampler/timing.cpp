// Ported from OpenUtau's Classic/Hifisampler/HifiSampler.cs, which is ported from hifisampler's
// backend/resampler.py (https://github.com/openhachimi/hifisampler), licensed under the Apache License 2.0 (see ../LICENSE).
// Modified: translated from Python to C# for OpenUtau, from C# to Swift for autau, and from Swift to C++.
#include "timing.h"

#include "numbers.h"
#include "tension.h"

namespace ou {
namespace {

/// From one frame of the vocoder, and of the analysis, to the next.
constexpr double kHopSeconds = static_cast<double>(kHop) / kSampleRate;
constexpr double kOriginHopSeconds = static_cast<double>(kOriginHop) / kSampleRate;
/// Mel frames beyond the note on each side, for the vocoder's context.
constexpr double kFill = 6;
/// No phrase is longer than half of it, in milliseconds.
constexpr double kLongest = 20 * 60 * 1000;

/// As scipy.interpolate.Akima1DInterpolator has it, for points that are 1 apart.
std::vector<double> akimaSlopes(const std::vector<double> &values) {
    const auto count = static_cast<int64_t>(values.size());
    if (count <= 2) return {};
    // Two more on either side.
    std::vector<double> steps(count + 3), changes(count + 2), slopes(count);
    for (int64_t i = 1; i < count; i++) steps[i + 1] = values[i] - values[i - 1];
    steps[1] = 2 * steps[2] - steps[3];
    steps[0] = 2 * steps[1] - steps[2];
    steps[count + 1] = 2 * steps[count] - steps[count - 1];
    steps[count + 2] = 2 * steps[count + 1] - steps[count];
    for (int64_t i = 0; i < count + 2; i++) changes[i] = std::abs(steps[i + 1] - steps[i]);
    double largest = 0;
    for (int64_t i = 0; i < count; i++) largest = std::max(largest, changes[i] + changes[i + 2]);
    for (int64_t i = 0; i < count; i++) {
        const double before = changes[i], after = changes[i + 2];
        slopes[i] = before + after > 1e-9 * largest ? (after * steps[i + 1] + before * steps[i + 2]) / (before + after)
                                                    : 0.5 * (steps[i + 3] + steps[i]);
    }
    return slopes;
}

/// Where in a curve a time is.
double pointAt(double time, double interval, int64_t last) {
    const double position = time / interval;
    // An interval can be so short that it is 0.
    return position > 0 ? std::min(position, static_cast<double>(last)) : 0;
}

}  // namespace

NoteTiming::NoteTiming(const OuHifisamplerNote &note, int64_t sourceFrames) : sourceFrames_(sourceFrames), frames_(sourceFrames) {
    // Damaged oto entries can have anything.
    const auto isUsable = [](double value) { return std::abs(value) <= kLongest; };
    if (!isUsable(note.offset) || !isUsable(note.consonant) || !isUsable(note.duration) || note.duration < 0) {
        status = OU_HIFISAMPLER_TOO_LONG_NOTE;
        return;
    }
    const auto middle = [](int64_t frame) { return static_cast<double>(frame) * kOriginHopSeconds + kOriginHopSeconds / 2; };
    // The last frame is there for half its length.
    double total = middle(sourceFrames - 1) + kOriginHopSeconds / 2;
    const double consonantStretch = std::pow(2.0, 1 - static_cast<double>(note.velocity) / 100);
    const double start = note.offset / 1000;
    const double end = note.cutoff < 0 ? start - note.cutoff / 1000 : total - note.cutoff / 1000;
    const double consonantEnd = start + note.consonant / 1000;
    if (!(start < total)) status = OU_HIFISAMPLER_OFFSET_EXCEEDS_DURATION;
    else if (!(end > start)) status = OU_HIFISAMPLER_CUTOFF_BEFORE_OFFSET;
    else if (!(end > consonantEnd)) status = OU_HIFISAMPLER_CONSONANT_EXCEEDS_CUTOFF;
    if (status != OU_HIFISAMPLER_OK) return;
    // Whole milliseconds, as hifisampler reads it.
    length = std::trunc(note.duration) / 1000;
    double vowel = end - consonantEnd;
    if (note.loop != 0) {
        const auto frameAt = [](double time) { return toInteger(std::floor((time + kOriginHopSeconds / 2) / kOriginHopSeconds)); };
        // An oto entry can have the consonant end before the recording starts.
        loopStart_ = std::max<int64_t>(0, frameAt(consonantEnd));
        loopFrames_ = std::min(frameAt(end), sourceFrames) - loopStart_;
        if (loopFrames_ <= 0) {
            status = OU_HIFISAMPLER_CONSONANT_EXCEEDS_CUTOFF;
            return;
        }
        // Enough for the length, after the vowel itself.
        const int64_t added = toInteger(std::floor(length / kOriginHopSeconds)) + 1;
        vowel = static_cast<double>(added) * kOriginHopSeconds;
        frames_ = loopStart_ + loopFrames_ + added;
        total = middle(frames_ - 1) + kOriginHopSeconds / 2;
    }
    const double vowelStretch = vowel < length ? length / vowel : 1;

    const double consonantLength = consonantEnd * consonantStretch;
    const double count = std::floor((consonantLength + (total - consonantEnd) * vowelStretch) / kHopSeconds) + 1;
    const double first = std::floor((start * consonantStretch + kHopSeconds / 2) / kHopSeconds);
    const double last = std::floor((length + consonantLength + kHopSeconds / 2) / kHopSeconds);
    const int64_t from = toInteger(first > kFill ? first - kFill : 0);
    const int64_t to = std::max(from, toInteger(std::min(count, last + kFill)));
    // A slow consonant can make it longer than what was asked for.
    if (static_cast<double>(to - from) * kHopSeconds > 3 * kLongest / 1000) {
        status = OU_HIFISAMPLER_TOO_LONG_NOTE;
        return;
    }
    newStart = start * consonantStretch - static_cast<double>(from) * kHopSeconds;
    newEnd = length + consonantLength - static_cast<double>(from) * kHopSeconds;

    // Frames often fall right between two of the analysis. Which one is taken then depends on the order of these steps.
    const double latest = middle(frames_ - 1);
    times.reserve(to - from);
    for (int64_t frame = from; frame < to; frame++) {
        const double time = static_cast<double>(frame) * kHopSeconds + kHopSeconds / 2;
        const double source = time < consonantLength ? time / consonantStretch : consonantEnd + (time - consonantLength) / vowelStretch;
        times.push_back(clamp(source, 0.0, latest));
    }
}

int64_t NoteTiming::sourceFrame(int64_t frame) const {
    return loopFrames_ == 0 || frame < loopStart_ ? frame : loopStart_ + reflected(frame - loopStart_, loopFrames_);
}

NoteTiming::Interval NoteTiming::interval(double time) const {
    const double position = time / kOriginHopSeconds - 0.5;
    const int64_t index = clamp<int64_t>(toInteger(std::floor(position)), 0, frames_ - 2);
    return {sourceFrame(index), sourceFrame(index + 1), position - static_cast<double>(index)};
}

double NoteTiming::voicedRatio(const PitchTrack &f0, double interval) const {
    if (f0.count == 0) return 0;
    int64_t count = 0, voiced = 0;
    for (size_t k = 0; k < times.size(); k++) {
        const double time = static_cast<double>(k) * kHopSeconds;
        if (!(time >= newStart && time < newStart + length)) continue;
        const int64_t frame = clamp<int64_t>(toNearest(times[k] / kOriginHopSeconds - 0.5), 0, frames_ - 1);
        const int64_t index = toInteger((static_cast<double>(sourceFrame(frame)) + 0.5) * kOriginHopSeconds / interval);
        count++;
        if (f0.at(std::min(index, f0.start + f0.count - 1)) > 40) voiced++;
    }
    return count == 0 ? 0 : static_cast<double>(voiced) / static_cast<double>(count);
}

std::vector<double> NoteTiming::sourceValues(const std::vector<double> &points, double none, double interval) const {
    std::vector<double> result(sourceFrames_, none);
    if (points.empty()) return result;
    const auto last = static_cast<int64_t>(points.size()) - 1;
    std::vector<double> sums(sourceFrames_), weights(sourceFrames_);
    for (size_t k = 0; k < times.size(); k++) {
        const double position = pointAt(static_cast<double>(k) * kHopSeconds - newStart, interval, last);
        const auto point = static_cast<int64_t>(position);
        const double value = points[point] + (points[std::min(point + 1, last)] - points[point]) * (position - static_cast<double>(point));
        // The two frames that the vocoder's frame is made from.
        const double frame = clamp(times[k] / kOriginHopSeconds - 0.5, 0.0, static_cast<double>(frames_ - 1));
        const auto index = static_cast<int64_t>(frame);
        const int64_t lower = sourceFrame(index), upper = sourceFrame(std::min(index + 1, frames_ - 1));
        const double weight = frame - static_cast<double>(index);
        sums[lower] += (1 - weight) * value;
        weights[lower] += 1 - weight;
        sums[upper] += weight * value;
        weights[upper] += weight;
    }
    std::vector<int64_t> known;
    for (int64_t i = 0; i < sourceFrames_; i++) {
        if (weights[i] > 1e-9) known.push_back(i);
    }
    if (known.empty()) return result;
    const auto mean = [&](int64_t i) { return sums[i] / weights[i]; };
    for (int64_t i = 0; i < sourceFrames_; i++) result[i] = mean(i <= known.front() ? known.front() : known.back());
    for (size_t n = 1; n < known.size(); n++) {
        const int64_t a = known[n - 1], b = known[n];
        for (int64_t i = a; i < b; i++) result[i] = mean(a) + (mean(b) - mean(a)) * static_cast<double>(i - a) / static_cast<double>(b - a);
    }
    return result;
}

double interpolated(const std::vector<double> &values, double position) {
    const auto last = static_cast<int64_t>(values.size()) - 1;
    position = clamp(position, 0.0, static_cast<double>(last));
    const auto index = static_cast<int64_t>(position);
    if (index >= last) return values[index];
    return values[index] + (values[index + 1] - values[index]) * (position - static_cast<double>(index));
}

double valueAt(const std::vector<double> &values, int64_t sample) {
    return interpolated(values, static_cast<double>(sample) / static_cast<double>(kOriginHop) - 0.5);
}

double NotePitch::frequency(double tone) { return usablePitch(440 * std::pow(2.0, (tone - 69) / 12)); }

std::vector<double> NotePitch::bent(const OuHifisamplerNote &note) {
    std::vector<double> tones(note.bendCount);
    for (int64_t i = 0; i < note.bendCount; i++) tones[i] = static_cast<double>(note.bends[i]) / 100 + static_cast<double>(note.tone);
    return tones;
}

NotePitch::NotePitch(const OuHifisamplerNote &note, double start) : start_(start), interval_(note.bendInterval / 1000), values_(bent(note)) {
    // hifisampler ends the bend with a point of its own.
    values_.push_back(note.tone);
    slopes_ = akimaSlopes(values_);
}

double NotePitch::at(double time) const {
    const auto last = static_cast<int64_t>(values_.size()) - 1;
    if (last == 0) return values_[0];
    const double position = pointAt(time - start_, interval_, last);
    const int64_t index = std::min(static_cast<int64_t>(position), last - 1);
    const double x = position - static_cast<double>(index), y = values_[index], step = values_[index + 1] - y;
    if (slopes_.empty()) return y + step * x;
    const double bend = slopes_[index] + slopes_[index + 1] - 2 * step;
    return ((bend * x + step - slopes_[index] - bend) * x + slopes_[index]) * x + y;
}

}  // namespace ou
