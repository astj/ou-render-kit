// Ported from OpenUtau (MIT, Copyright (c) 2014 StAkira): Render/Worldline.cs, and
// ApplyDynamics of Render/Renderers.cs, AddDirects of Classic/WorldlineRenderer.cs, ApplyEnvelope of Classic/ResamplerItem.cs
#include "cphrase.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <memory>
#include <optional>
#include <vector>

#include "attempt.h"
#include "cworldline.h"
#include "ou_glottal.h"

// Every step is rounded on its own, on any processor.
#if defined(__clang__)
#pragma STDC FP_CONTRACT OFF
#endif

namespace {

constexpr int kSampleRate = 44100, kFftSize = 2048;
constexpr int64_t kBins = kPhraseBins;
constexpr int64_t kLongestPhrase = 70000;
/// The engine counts samples and values of a range in `int`.
constexpr int64_t kLongestRange = 1 << 19;
constexpr double kLargest = 1e9, kHighestF0 = 20000;

AnalysisConfig configFor(int32_t hopSize) {
    AnalysisConfig config;
    InitAnalysisConfig(&config, kSampleRate, hopSize, kFftSize);
    return config;
}

/// The noise of R1.1 takes windows of two hops, which have to fit in a transform.
bool isHopSize(int32_t hopSize, bool hasHarmonics) { return hopSize >= 64 && hopSize <= (hasHarmonics ? kFftSize / 2 : kFftSize); }

/// False for NaN as well.
bool isSane(double value) { return std::fabs(value) <= kLargest; }

bool isSource(const PhraseSource *s) {
    return s && isHopSize(s->hop_size, s->harmonics != nullptr) && s->first_frame >= 0 && s->sample_count >= 0 && s->frame_count >= 0 &&
           s->total_samples >= 0 && s->total_frames >= 0 && (s->samples || s->sample_count == 0) && (s->f0 || s->frame_count == 0) &&
           isSane(s->average_f0) && std::isfinite(s->peak) && s->peak >= 0;
}

bool isSegment(const PhraseSegment *s) {
    if (!s) return false;
    for (double value : {s->offset, s->consonant, s->cutoff, s->skip, s->stretched_length, s->position, s->length, s->fade_in, s->fade_out,
                         s->gender, s->breathiness}) {
        if (!isSane(value)) return false;
    }
    return true;
}

/// Frames of the recording that a segment sounds, and those that get analyzed: two more on each side.
struct Frames {
    int64_t first, end, from, to;
};

PhraseResult findFrames(const PhraseSource &source, const PhraseSegment &segment, Frames &frames) {
    const double frameMs = configFor(source.hop_size).frame_ms;
    const double totalMs = static_cast<double>(source.total_samples) / static_cast<double>(kSampleRate) * 1000;
    const double endMs = segment.cutoff < 0 ? segment.offset - segment.cutoff : totalMs - segment.cutoff;
    frames.first = std::max<int64_t>(0, static_cast<int64_t>(segment.offset / frameMs));
    frames.end = std::min<int64_t>(source.total_frames, static_cast<int64_t>(std::ceil(endMs / frameMs)));
    if (frames.end <= frames.first) return kPhraseEmpty;
    frames.from = std::max<int64_t>(0, frames.first - 2);
    frames.to = std::min<int64_t>(source.total_frames, frames.end + 2);
    return kPhraseOk;
}

/// The samples of the recording that a range has; the rest of it is silence.
struct Samples {
    int64_t from, to;
};

Samples samplesOf(const PhraseSource &source, int64_t from, int64_t to) {
    const int64_t begin = from * source.hop_size;
    return {begin, std::max(begin, std::min<int64_t>(source.total_samples, to * source.hop_size))};
}

bool hasFrames(const PhraseSource &source, int64_t from, int64_t to) {
    return from >= source.first_frame && to <= static_cast<int64_t>(source.first_frame) + source.frame_count;
}

bool hasSamples(const PhraseSource &source, int64_t from, int64_t to) {
    const Samples needed = samplesOf(source, from, to);
    const int64_t start = static_cast<int64_t>(source.first_frame) * source.hop_size;
    return needed.from == needed.to || (needed.from >= start && needed.to <= start + source.sample_count);
}

bool areF0(const double *f0, int64_t count) {
    return std::all_of(f0, f0 + count, [](double value) { return value >= 0 && value <= kHighestF0; });
}

/// Whether a range from the caller can be used: it is in the recording, and what it needs was given and is in order.
PhraseResult checkRange(const PhraseSource &source, int64_t from, int64_t to, bool needsSamples) {
    if (from < 0 || to <= from || to > source.total_frames || to - from > kLongestRange) return kPhraseFailed;
    if (!hasFrames(source, from, to) || (needsSamples && !hasSamples(source, from, to))) return kPhraseMissing;
    if (!areF0(source.f0 + (from - source.first_frame), to - from)) return kPhraseFailed;
    if (!needsSamples) return kPhraseOk;
    const Samples samples = samplesOf(source, from, to);
    const int64_t start = static_cast<int64_t>(source.first_frame) * source.hop_size;
    for (const float *whole : {source.samples, source.harmonics}) {
        if (!whole) continue;
        for (int64_t i = samples.from; i < samples.to; i++) {
            if (!std::isfinite(whole[i - start])) return kPhraseFailed;
        }
    }
    return kPhraseOk;
}

/// The samples of a range, with silence where the recording has ended.
std::vector<float> cut(const PhraseSource &source, const float *whole, int64_t from, int64_t to) {
    std::vector<float> result((to - from) * source.hop_size, 0.0f);
    const Samples samples = samplesOf(source, from, to);
    const int64_t start = static_cast<int64_t>(source.first_frame) * source.hop_size;
    if (samples.to > samples.from) std::copy(whole + (samples.from - start), whole + (samples.to - start), result.begin());
    return result;
}

/// Brings the peak towards 0.5. Mostly unvoiced ranges go by the peak of the whole file instead of their own, or consonants
/// would be blown up.
double levelingGain(float peak, const double *f0, int64_t frames, double f0Floor, float filePeak, int32_t amount) {
    const double voiced = static_cast<double>(std::count_if(f0, f0 + frames, [&](double value) { return value > f0Floor; })) /
                          static_cast<double>(frames);
    const float weight = static_cast<float>(1 / (1 + std::exp(5 - 10 * voiced)));
    const float level = peak * weight + filePeak * (1 - weight);
    if (level < 1e-3f) return 1;
    return std::pow(0.5 / static_cast<double>(level), static_cast<double>(amount) * 0.01);
}

/// What a frame of the stretched sound takes from the analyzed range: between `index` and `next`, `t` of the way.
struct Frame {
    int64_t index, next;
    double t, f0, modulation, stretch;

    bool isFinite() const { return std::isfinite(f0) && std::isfinite(modulation) && std::isfinite(stretch); }
};

/// The consonant keeps its speed, set by the velocity. The rest is slowed down to fill the length, never sped up.
class Stretch {
public:
    int64_t totalCount;

    Stretch(const PhraseSource &source, const PhraseSegment &segment, const Frames &frames)
        : f0_(source.f0 + (frames.from - source.first_frame)), count_(frames.to - frames.from), lead_(frames.first - frames.from),
          average_(source.average_f0), amount_(segment.modulation), consonant_(segment.consonant) {
        const AnalysisConfig config = configFor(source.hop_size);
        frameMs_ = config.frame_ms;
        f0Floor_ = static_cast<double>(config.f0_floor);
        offsetInFrame_ = std::max(0.0, segment.offset - static_cast<double>(frames.first) * frameMs_);
        totalCount = static_cast<int64_t>(std::ceil(segment.stretched_length / frameMs_));
        consonantSpeed_ = std::pow(0.5, 1 - static_cast<double>(segment.velocity) / 100);
        const double sourceVowelMs = static_cast<double>(frames.end - frames.first) * frameMs_ - offsetInFrame_ - segment.consonant;
        consonantMs_ = segment.consonant / consonantSpeed_;
        const double vowelMs = static_cast<double>(totalCount) * frameMs_ - consonantMs_;
        vowelSpeed_ = vowelMs > 0 ? std::min(std::max(sourceVowelMs / vowelMs, 0.01), 1.0) : 1;
    }

    /// False when the values are so far out that there is no such frame.
    bool at(int64_t frame, Frame &result) const {
        const double ms = static_cast<double>(frame) * frameMs_;
        const double sourceMs = ms < consonantMs_ ? ms * consonantSpeed_ : consonant_ + (ms - consonantMs_) * vowelSpeed_;
        result.stretch = 1 / (ms < consonantMs_ ? consonantSpeed_ : vowelSpeed_);
        double position = (sourceMs + offsetInFrame_) / frameMs_ + static_cast<double>(lead_);
        if (std::isnan(position)) return false;
        position = std::min(std::max(position, 0.0), static_cast<double>(count_ - 1));
        result.index = static_cast<int64_t>(position);
        result.next = std::min(result.index + 1, count_ - 1);
        result.t = result.index + 1 < count_ ? position - static_cast<double>(result.index) : 0;
        result.f0 = f0_[result.index] * (1 - result.t) + f0_[result.next] * result.t;
        result.modulation = deviation(f0_[result.index]) * (1 - result.t) + deviation(f0_[result.next]) * result.t;
        return result.isFinite();
    }

private:
    /// How far the sample's own pitch is from its average there. Values far off are mistakes of the pitch detection.
    double deviation(double f0) const {
        if (amount_ == 0 || !(f0 > f0Floor_) || !(average_ > 0) || !(std::fabs(std::log2(f0 / average_)) < 0.5)) return 1;
        return std::pow(f0 / average_, static_cast<double>(amount_) * 0.01);
    }

    const double *f0_;
    int64_t count_, lead_;
    double average_;
    int32_t amount_;
    double consonant_;
    double frameMs_, f0Floor_, offsetInFrame_, consonantSpeed_, consonantMs_, vowelSpeed_;
};

/// Row `frame` of one of the parts of an analysis.
void interpolate(const float *part, const Frame &frame, double *row) {
    for (int64_t k = 0; k < kBins; k++) {
        row[k] = static_cast<double>(part[frame.index * kBins + k]) * (1 - frame.t) +
                 static_cast<double>(part[frame.next * kBins + k]) * frame.t;
    }
}

/// The shape of the glottal source in each frame of an analyzed range, from the spectrum of the harmonic part.
std::vector<double> rdTrack(const float *harmonic, const double *f0, int64_t count, const AnalysisConfig &config) {
    constexpr double binHz = static_cast<double>(kSampleRate) / kFftSize;
    std::vector<std::optional<double>> measured(count);
    std::vector<double> amplitudes;
    for (int64_t i = 0; i < count; i++) {
        if (!(f0[i] > static_cast<double>(config.f0_floor))) continue;
        const auto harmonics = static_cast<int64_t>(std::min(ou::kHighestFit / f0[i], static_cast<double>(kBins - 2) * binHz / f0[i]));
        if (harmonics < 2) continue;
        amplitudes.resize(harmonics);
        const float *power = harmonic + i * kBins;
        for (int64_t k = 0; k < harmonics; k++) {
            const double position = static_cast<double>(k + 1) * f0[i] / binHz;
            const auto bin = static_cast<int64_t>(position);
            const double t = position - static_cast<double>(bin);
            amplitudes[k] = std::sqrt(static_cast<double>(power[bin]) * (1 - t) + static_cast<double>(power[bin + 1]) * t);
        }
        measured[i] = ou::fitRd(amplitudes, f0[i]);
    }
    // Over 20 milliseconds.
    return ou::smoothRd(measured, std::max<int64_t>(1, static_cast<int64_t>(std::nearbyint(20 / config.frame_ms))));
}

/// The same for the range of a segment, from its whole analysis.
std::vector<double> rdOf(const PhraseSource &source, const Frames &frames, const float *analysis) {
    const int64_t count = frames.to - frames.from;
    return rdTrack(analysis + 2 * count * kBins, source.f0 + (frames.from - source.first_frame), count, configFor(source.hop_size));
}

/// Grows ahead, so that adding segment by segment does not copy the whole phrase each time.
template <typename T>
void reserve(std::vector<T> &values, size_t count) {
    if (count > values.capacity()) values.reserve(std::max(count, values.capacity() + values.capacity() / 2));
}

/// The engine shifts by `lround((gender - 0.5) * 200)`.
bool shifts(double gender) { return std::fabs((gender - 0.5) * 200) >= 0.5; }

/// Far past where the engine saturates; more would not fit the integers it rounds to.
double bounded(double value) { return std::min(std::max(value, -100.0), 100.0); }

}  // namespace

struct Phrase {
    int32_t hopSize;
    bool hasHarmonics;
    double frameMs, f0Floor;
    std::vector<double> f0, spectrum, aperiodicity, harmonic, gender, breathiness, stretch, modulation, rd;
    std::vector<uint8_t> isUsed;
    bool isNote = false, isPitched = false, isCurved = false;
    /// Empty for what does not change.
    std::vector<double> genderCurve, breathinessCurve, tensionCurve, voicingCurve;

    int64_t count() const { return static_cast<int64_t>(f0.size()); }

    bool reserveFrames(size_t n) {
        return ou::attempt([&] {
            for (auto *each : {&f0, &gender, &breathiness, &stretch, &modulation, &rd}) reserve(*each, n);
            reserve(isUsed, n);
            reserve(spectrum, n * kBins);
            reserve(aperiodicity, n * kBins);
            if (hasHarmonics) reserve(harmonic, n * kBins);
        });
    }

    /// The new frames are silent. Nothing changes when there is no memory.
    bool grow(int64_t frames) {
        if (frames <= count()) return true;
        const size_t n = static_cast<size_t>(frames), values = n * kBins;
        if (!reserveFrames(n)) return false;
        f0.resize(n, 0);
        gender.resize(n, 0.5);
        breathiness.resize(n, 0.5);
        stretch.resize(n, 1);
        modulation.resize(n, 1);
        rd.resize(n, 1);
        isUsed.resize(n, 0);
        spectrum.resize(values, 1e-12);
        aperiodicity.resize(values, 1);
        if (hasHarmonics) harmonic.resize(values, 1e-12);
        return true;
    }
};

namespace {

/// What PhraseAdd and PhraseSetNote check alike.
PhraseResult checkAnalyzed(const Phrase *phrase, const PhraseSource *source, const PhraseSegment *segment, const PhraseRange *range,
                           const float *analysis, const double *rd, Frames &frames) {
    if (!phrase || phrase->isPitched || phrase->isCurved || !isSource(source) || !isSegment(segment) || !range || !analysis) return kPhraseFailed;
    if (source->hop_size != phrase->hopSize || (source->harmonics != nullptr) != phrase->hasHarmonics) return kPhraseFailed;
    const PhraseResult found = findFrames(*source, *segment, frames);
    if (found != kPhraseOk) return found;
    if (range->from != frames.from || range->to != frames.to) return kPhraseFailed;
    const PhraseResult checked = checkRange(*source, frames.from, frames.to, false);
    if (checked != kPhraseOk) return checked;
    if (rd) {
        // The fitted range is 0.02 to 3. Allow for rounding when smoothing it.
        const auto valid = [](double value) { return value >= 0.01 && value <= 4; };
        if (!phrase->hasHarmonics || !std::all_of(rd, rd + (frames.to - frames.from), valid)) return kPhraseFailed;
    }
    // Spectra and aperiodicities cannot be negative, and the engine's noise does not take what is not a number.
    const int64_t values = (frames.to - frames.from) * kBins * (phrase->hasHarmonics ? 3 : 2);
    const bool isSound = std::all_of(analysis, analysis + values, [](float value) { return value >= 0 && value <= FLT_MAX; });
    return isSound ? kPhraseOk : kPhraseFailed;
}

/// The tension of R1.1 changes only the harmonics, by what it does to the glottal source. The engine is to get none then.
/// Empty when there is none.
std::vector<double> tenseHarmonic(const Phrase &phrase, const std::vector<double> &tensions, const std::vector<double> &gender) {
    constexpr double binHz = static_cast<double>(kSampleRate) / kFftSize;
    std::vector<double> result;
    for (int64_t frame = 0; frame < phrase.count(); frame++) {
        const double f0 = phrase.f0[frame], tension = (tensions[frame] - 0.5) * 200;
        if (!(f0 > phrase.f0Floor) || std::fabs(tension) < 1e-9) continue;
        if (result.empty()) result = phrase.harmonic;
        const std::vector<double> gains = ou::tensionGains(phrase.rd[frame], tension, f0);
        // The engine shifts the gender later, and moves a frequency to this part of it.
        const double ratio = std::pow(2.0, std::round((gender[frame] - 0.5) * 200) * 0.01);
        for (int64_t k = 0; k < kBins; k++) {
            const double gain = ou::gainAt(static_cast<double>(k) * binHz / ratio / f0 - 1, gains);
            result[frame * kBins + k] *= gain * gain;
        }
    }
    return result;
}

/// Leaves the frames alone where the curve is 0, even those out of 0...1.
void addCurve(std::vector<double> &values, const std::vector<double> &curve) {
    if (curve.empty()) return;
    for (size_t i = 0; i < values.size(); i++) {
        const double change = curve[std::min(i, curve.size() - 1)];
        if (change != 0) values[i] = std::min(std::max(values[i] + change, 0.0), 1.0);
    }
}

}  // namespace

PhraseResult PhraseFindRange(const PhraseSource *source, const PhraseSegment *segment, PhraseRange *range) {
    if (!isSource(source) || !isSegment(segment) || !range) return kPhraseFailed;
    Frames frames;
    const PhraseResult found = findFrames(*source, *segment, frames);
    if (found != kPhraseOk) return found;
    const PhraseResult checked = checkRange(*source, frames.from, frames.to, true);
    if (checked != kPhraseOk) return checked;
    // Silence beyond the recording cannot raise the peak.
    const Samples samples = samplesOf(*source, frames.from, frames.to);
    const int64_t start = static_cast<int64_t>(source->first_frame) * source->hop_size;
    float peak = 0;
    for (int64_t i = samples.from; i < samples.to; i++) peak = std::max(peak, std::fabs(source->samples[i - start]));
    const double leveling = levelingGain(peak, source->f0 + (frames.from - source->first_frame), frames.to - frames.from,
                                         static_cast<double>(configFor(source->hop_size).f0_floor), source->peak, segment->normalize);
    if (!(std::fabs(leveling) <= FLT_MAX)) return kPhraseFailed;
    const float gain = static_cast<float>(segment->volume) * 0.01f * static_cast<float>(leveling);
    if (!std::isfinite(gain)) return kPhraseFailed;
    *range = {static_cast<int32_t>(frames.from), static_cast<int32_t>(frames.to), gain};
    return kPhraseOk;
}

int64_t PhraseAnalysisSize(const PhraseSource *source, const PhraseRange *range) {
    if (!isSource(source) || !range) return 0;
    const int64_t from = range->from, to = range->to;
    if (from < 0 || to <= from || to > source->total_frames || to - from > kLongestRange) return 0;
    if (!hasFrames(*source, from, to) || !hasSamples(*source, from, to)) return 0;
    return (to - from) * kBins * (source->harmonics ? 3 : 2);
}

PhraseResult PhraseAnalyze(const PhraseSource *source, const PhraseRange *range, float *analysis) {
    return PhraseAnalyzeWithRd(source, range, analysis, nullptr);
}

PhraseResult PhraseAnalyzeWithRd(const PhraseSource *source, const PhraseRange *range, float *analysis, double *rd) {
    if (!isSource(source) || !range || !analysis || (rd && !source->harmonics) || !std::isfinite(range->gain)) return kPhraseFailed;
    const int64_t from = range->from, to = range->to;
    const PhraseResult checked = checkRange(*source, from, to, true);
    if (checked != kPhraseOk) return checked;
    bool isDone = false;
    const bool hadMemory = ou::attempt([&] {
        const AnalysisConfig config = configFor(source->hop_size);
        const float gain = range->gain;
        const int64_t count = to - from, values = count * kBins;
        const auto scaled = [&](const float *whole, std::vector<float> &result) {
            result = cut(*source, whole, from, to);
            for (float &sample : result) sample = sample * gain;
            return std::all_of(result.begin(), result.end(), [](float value) { return std::isfinite(value); });
        };
        std::vector<float> samples, harmonics;
        if (!scaled(source->samples, samples) || (source->harmonics && !scaled(source->harmonics, harmonics))) return;
        const double *given = source->f0 + (from - source->first_frame);
        std::vector<double> f0(given, given + count), spectrum(values), aperiodicity(values), harmonic(source->harmonics ? values : 0);
        const int length = static_cast<int>(samples.size());
        if (source->harmonics) {
            HnAnalysisF0In(&config, samples.data(), harmonics.data(), length, f0.data(), static_cast<int>(count), spectrum.data(),
                           harmonic.data(), aperiodicity.data());
        } else {
            WorldAnalysisF0In(&config, samples.data(), length, f0.data(), static_cast<int>(count), spectrum.data(), aperiodicity.data());
        }
        isDone = true;
        float *out = analysis;
        for (const std::vector<double> *part : {&spectrum, &aperiodicity, &harmonic}) {
            for (double value : *part) {
                const bool fits = std::fabs(value) <= FLT_MAX;
                isDone = isDone && fits;
                *out++ = fits ? static_cast<float>(value) : 0;
            }
        }
        if (isDone && rd) {
            const auto track = rdTrack(analysis + 2 * values, given, count, config);
            std::copy(track.begin(), track.end(), rd);
        }
    });
    return hadMemory && isDone ? kPhraseOk : kPhraseFailed;
}

Phrase *PhraseCreate(int32_t hop_size, int32_t has_harmonics) {
    if (!isHopSize(hop_size, has_harmonics != 0)) return nullptr;
    std::unique_ptr<Phrase> phrase;
    if (!ou::attempt([&] { phrase = std::make_unique<Phrase>(); })) return nullptr;
    const AnalysisConfig config = configFor(hop_size);
    phrase->hopSize = hop_size;
    phrase->hasHarmonics = has_harmonics != 0;
    phrase->frameMs = config.frame_ms;
    phrase->f0Floor = static_cast<double>(config.f0_floor);
    return phrase.release();
}

PhraseResult PhraseReserve(Phrase *phrase, double end_ms) {
    if (!phrase || phrase->count() != 0 || !isSane(end_ms) || end_ms < 0) return kPhraseFailed;
    // PhraseAdd includes the frame at the rounded end.
    const int64_t end = static_cast<int64_t>(std::nearbyint(end_ms / phrase->frameMs));
    if (end >= kLongestPhrase || !phrase->reserveFrames(static_cast<size_t>(end + 1))) return kPhraseFailed;
    return kPhraseOk;
}

PhraseResult PhraseAdd(Phrase *phrase, const PhraseSource *source, const PhraseSegment *segment, const PhraseRange *range,
                       const float *analysis) {
    return PhraseAddWithRd(phrase, source, segment, range, analysis, nullptr);
}

PhraseResult PhraseAddWithRd(Phrase *phrase, const PhraseSource *source, const PhraseSegment *segment, const PhraseRange *range,
                             const float *analysis, const double *rd) {
    Frames frames;
    const PhraseResult checked = checkAnalyzed(phrase, source, segment, range, analysis, rd, frames);
    if (checked != kPhraseOk) return checked;
    if (phrase->isNote) return kPhraseFailed;

    const double frameMs = phrase->frameMs;
    const auto frameAt = [&](double ms) { return static_cast<int64_t>(std::nearbyint(ms / frameMs)); };
    const int64_t skipped = frameAt(segment->skip);
    const int64_t start = std::max<int64_t>(0, frameAt(segment->position));
    const int64_t fadeInEnd = std::max(start + 1, frameAt(segment->position + segment->fade_in));
    const int64_t end = frameAt(segment->position + segment->length);
    const int64_t fadeOutStart = std::min(end - 1, frameAt(segment->position + segment->length - segment->fade_out));
    if (end >= kLongestPhrase) return kPhraseFailed;

    const Stretch stretch(*source, *segment, frames);
    // Only the frames that will sound. `skip` is negative when the segment starts before the sample does.
    const int64_t total = std::max<int64_t>(0, stretch.totalCount);
    const int64_t lower = std::min(std::max<int64_t>(0, skipped), total);
    const int64_t upper = std::min(std::max({int64_t(0), skipped, skipped + end - start}), total);
    const int64_t skip = std::min<int64_t>(0, skipped);
    // A lengthened preutterance can start before the sample does; that part stays silent.
    const int64_t first = std::max(start, start - skip);
    const int64_t last = std::min(end, start - skip + upper - lower);

    Frame frame;
    for (int64_t at = first; at < last; at++) {
        if (!stretch.at(lower + skip + at - start, frame)) return kPhraseFailed;
    }
    const int64_t values = (frames.to - frames.from) * kBins;
    std::vector<double> row, estimated;
    if (!ou::attempt([&] {
            row.resize(kBins);
            if (phrase->hasHarmonics && !rd) {
                estimated = rdOf(*source, frames, analysis);
                rd = estimated.data();
            }
        }) ||
        !phrase->grow(end + 1)) {
        return kPhraseFailed;
    }

    const double gender = segment->gender, breathiness = segment->breathiness;
    for (int64_t at = first; at < last; at++) {
        const double weight = at < fadeInEnd ? static_cast<double>(at - start) / static_cast<double>(fadeInEnd - start)
                              : at >= fadeOutStart ? static_cast<double>(end - at) / static_cast<double>(end - fadeOutStart)
                                                   : 1.0;
        stretch.at(lower + skip + at - start, frame);
        const bool isUsed = phrase->isUsed[at] != 0;
        if (!isUsed || weight > 0.5) phrase->f0[at] = frame.f0;
        const double old = isUsed ? 1 - weight : 0, fresh = isUsed ? weight : 1;
        phrase->gender[at] = phrase->gender[at] * old + gender * fresh;
        phrase->breathiness[at] = phrase->breathiness[at] * old + breathiness * fresh;
        phrase->stretch[at] = phrase->stretch[at] * old + frame.stretch * fresh;
        phrase->modulation[at] = phrase->modulation[at] * old + frame.modulation * fresh;
        interpolate(analysis, frame, row.data());
        double *spectrum = &phrase->spectrum[at * kBins];
        for (int64_t k = 0; k < kBins; k++) spectrum[k] += row[k] * weight;
        interpolate(analysis + values, frame, row.data());
        double *aperiodicity = &phrase->aperiodicity[at * kBins];
        for (int64_t k = 0; k < kBins; k++) aperiodicity[k] = aperiodicity[k] * old + row[k] * fresh;
        if (phrase->hasHarmonics) {
            phrase->rd[at] = phrase->rd[at] * old + (rd[frame.index] * (1 - frame.t) + rd[frame.next] * frame.t) * fresh;
            interpolate(analysis + 2 * values, frame, row.data());
            double *harmonic = &phrase->harmonic[at * kBins];
            for (int64_t k = 0; k < kBins; k++) harmonic[k] += row[k] * weight;
        }
        phrase->isUsed[at] = 1;
    }
    return kPhraseOk;
}

PhraseResult PhraseSetNote(Phrase *phrase, const PhraseSource *source, const PhraseSegment *segment, const PhraseRange *range,
                           const float *analysis, int32_t first_frame, int32_t frame_count) {
    return PhraseSetNoteWithRd(phrase, source, segment, range, analysis, nullptr, first_frame, frame_count);
}

PhraseResult PhraseSetNoteWithRd(Phrase *phrase, const PhraseSource *source, const PhraseSegment *segment, const PhraseRange *range,
                                 const float *analysis, const double *rd, int32_t first_frame, int32_t frame_count) {
    Frames frames;
    const PhraseResult checked = checkAnalyzed(phrase, source, segment, range, analysis, rd, frames);
    if (checked != kPhraseOk) return checked;
    if (phrase->count() != 0 || frame_count < 0 || frame_count > kLongestPhrase) return kPhraseFailed;

    const Stretch stretch(*source, *segment, frames);
    if (stretch.totalCount <= 0) return kPhraseFailed;
    // The outermost frames repeat, to let synthesis settle.
    const auto stretched = [&](int64_t i) { return std::min(std::max<int64_t>(int64_t(first_frame) + i, 0), stretch.totalCount - 1); };
    Frame frame;
    for (int64_t i = 0; i < frame_count; i++) {
        if (!stretch.at(stretched(i), frame)) return kPhraseFailed;
    }
    std::vector<double> estimated;
    if (!ou::attempt([&] {
            if (phrase->hasHarmonics && !rd) {
                estimated = rdOf(*source, frames, analysis);
                rd = estimated.data();
            }
        }) ||
        !phrase->grow(frame_count)) {
        return kPhraseFailed;
    }
    phrase->isNote = true;

    const int64_t values = (frames.to - frames.from) * kBins;
    for (int64_t i = 0; i < frame_count; i++) {
        stretch.at(stretched(i), frame);
        phrase->f0[i] = frame.f0;
        phrase->modulation[i] = frame.modulation;
        phrase->gender[i] = segment->gender;
        phrase->breathiness[i] = segment->breathiness;
        interpolate(analysis, frame, &phrase->spectrum[i * kBins]);
        interpolate(analysis + values, frame, &phrase->aperiodicity[i * kBins]);
        if (phrase->hasHarmonics) {
            phrase->rd[i] = rd[frame.index] * (1 - frame.t) + rd[frame.next] * frame.t;
            interpolate(analysis + 2 * values, frame, &phrase->harmonic[i * kBins]);
        }
    }
    return kPhraseOk;
}

PhraseResult PhraseSetPitch(Phrase *phrase, const double *f0, int32_t count) {
    if (!phrase || phrase->isPitched || count < 0 || (!f0 && count > 0) || !std::all_of(f0, f0 + count, isSane)) return kPhraseFailed;
    const int64_t frames = phrase->count();
    const bool completes = !phrase->isNote && frames >= 2;
    const auto pitch = [&](int64_t frame) {
        const double value = frame < count ? f0[frame] : count > 0 ? f0[count - 1] : 0;
        return value * phrase->modulation[frame];
    };
    const auto isVoiced = [&](int64_t frame) {
        return phrase->f0[completes && frame == frames - 1 ? frame - 1 : frame] > phrase->f0Floor;
    };
    // Above this the engine loses its pulses, and writes past its buffers.
    for (int64_t frame = 0; frame < frames; frame++) {
        if (isVoiced(frame) && !(pitch(frame) <= kHighestF0)) return kPhraseFailed;
    }
    if (completes) {
        const int64_t to = frames - 1, from = frames - 2;
        phrase->f0[to] = phrase->f0[from];
        phrase->stretch[to] = phrase->stretch[from];
        phrase->gender[to] = phrase->gender[from];
        phrase->breathiness[to] = phrase->breathiness[from];
        phrase->rd[to] = phrase->rd[from];
        for (auto *values : {&phrase->spectrum, &phrase->aperiodicity, &phrase->harmonic}) {
            if (!values->empty()) std::copy_n(values->begin() + from * kBins, kBins, values->begin() + to * kBins);
        }
    }
    for (int64_t frame = 0; frame < frames; frame++) {
        if (phrase->f0[frame] > phrase->f0Floor) phrase->f0[frame] = pitch(frame);
    }
    phrase->isPitched = true;
    return kPhraseOk;
}

PhraseResult PhraseSetCurves(Phrase *phrase, const PhraseCurves *curves, int32_t count) {
    if (!phrase || phrase->isCurved || !curves || count < 0) return kPhraseFailed;
    const double *const given[] = {curves->gender, curves->breathiness, curves->tension, curves->voicing};
    for (const double *values : given) {
        if (values && !std::all_of(values, values + count, isSane)) return kPhraseFailed;
    }
    // No frames come after this, so more values are of no use.
    const int64_t used = std::min<int64_t>(count, phrase->count());
    std::vector<double> copies[4];
    if (!ou::attempt([&] {
            for (int i = 0; i < 4; i++) {
                if (given[i]) copies[i].assign(given[i], given[i] + used);
            }
        })) {
        return kPhraseFailed;
    }
    phrase->genderCurve.swap(copies[0]);
    phrase->breathinessCurve.swap(copies[1]);
    phrase->tensionCurve.swap(copies[2]);
    phrase->voicingCurve.swap(copies[3]);
    phrase->isCurved = true;
    return kPhraseOk;
}

int32_t PhraseFrameCount(const Phrase *phrase) { return phrase ? static_cast<int32_t>(phrase->count()) : 0; }

const double *PhraseF0(const Phrase *phrase) { return phrase ? phrase->f0.data() : nullptr; }

int32_t PhraseSampleCount(const Phrase *phrase) {
    return PhraseFrameCount(phrase) > 0 ? WorldSynthesisSampleCount(PhraseFrameCount(phrase), phrase->frameMs, kSampleRate) : 0;
}

PhraseResult PhraseSynthesize(const Phrase *phrase, double tension, double voicing, uint64_t seed, float *output) {
    if (!phrase || !isSane(tension) || !isSane(voicing)) return kPhraseFailed;
    const int32_t samples = PhraseSampleCount(phrase);
    if (samples == 0) return kPhraseOk;
    if (!output) return kPhraseFailed;
    const int count = static_cast<int>(phrase->count());
    // The engine reads before the start of a single frame.
    if (count < 2) {
        std::fill_n(output, samples, 0.0f);
        return kPhraseOk;
    }
    bool isFinite = true;
    const bool hadMemory = ou::attempt([&] {
        std::vector<double> y(samples), tensions(count, bounded(tension)), voicings(count, voicing), gender = phrase->gender,
            breathiness = phrase->breathiness;
        addCurve(gender, phrase->genderCurve);
        addCurve(breathiness, phrase->breathinessCurve);
        addCurve(tensions, phrase->tensionCurve);
        addCurve(voicings, phrase->voicingCurve);
        for (double &value : gender) value = bounded(value);
        // The engine does not write to what is cast here, except to the spectrum when it shifts the gender (and in R1.1,
        // which copies it first).
        const auto writable = [](const std::vector<double> &values) { return const_cast<double *>(values.data()); };
        if (phrase->hasHarmonics) {
            const std::vector<double> tense = tenseHarmonic(*phrase, tensions, gender);
            std::fill(tensions.begin(), tensions.end(), 0.5);
            WorldSynthesisContinuousNoise(writable(phrase->f0), count, writable(phrase->spectrum), writable(tense.empty() ? phrase->harmonic : tense),
                                          writable(phrase->aperiodicity), writable(phrase->stretch), kFftSize, phrase->hopSize, kSampleRate,
                                          seed, y.data(), gender.data(), tensions.data(), breathiness.data(), voicings.data());
        } else {
            std::vector<double> copy;
            if (std::any_of(gender.begin(), gender.end(), shifts)) copy = phrase->spectrum;
            WorldSynthesis(writable(phrase->f0), count, copy.empty() ? writable(phrase->spectrum) : copy.data(), false,
                           static_cast<int>(kBins), writable(phrase->aperiodicity), false, kFftSize, phrase->frameMs, kSampleRate, y.data(),
                           gender.data(), tensions.data(), breathiness.data(), voicings.data());
        }
        for (int32_t i = 0; i < samples; i++) {
            const bool fits = std::fabs(y[i]) <= FLT_MAX;
            isFinite = isFinite && fits;
            output[i] = fits ? static_cast<float>(y[i]) : 0;
        }
    });
    return hadMemory && isFinite ? kPhraseOk : kPhraseFailed;
}

void PhraseFree(Phrase *phrase) { delete phrase; }

PhraseResult PhraseApplyGains(float *samples, int32_t sample_count, const float *gains, const int32_t *ends, int32_t gain_count) {
    if (sample_count < 0 || gain_count < 0 || (!samples && sample_count > 0) || ((!gains || !ends) && gain_count > 0)) return kPhraseFailed;
    if (gain_count == 0) return kPhraseOk;
    if (!std::all_of(gains, gains + gain_count, isSane) || !std::is_sorted(ends, ends + gain_count)) return kPhraseFailed;
    int32_t start = 0;
    for (int32_t i = 0; i < gain_count; i++) {
        const int32_t end = std::min(std::max(ends[i], 0), sample_count);
        const float a = gains[i], b = i + 1 < gain_count ? gains[i + 1] : a;
        for (int32_t j = start; j < end; j++) {
            samples[j] *= a + (b - a) * static_cast<float>(j - start) / static_cast<float>(end - start);
        }
        start = end;
    }
    for (int32_t j = start; j < sample_count; j++) samples[j] *= gains[gain_count - 1];
    return kPhraseOk;
}

PhraseResult PhraseApplyDirect(float *samples, int32_t sample_count, const float *recording, int32_t recording_count, double offset,
                               double cutoff, double position, const PhraseEnvelopePoint *envelope, int32_t point_count) {
    if (sample_count < 0 || recording_count < 0 || point_count < 1 || !envelope || (!samples && sample_count > 0) ||
        (!recording && recording_count > 0) || !isSane(offset) || !isSane(cutoff) || !isSane(position)) {
        return kPhraseFailed;
    }
    for (int32_t i = 0; i < point_count; i++) {
        if (!isSane(envelope[i].x) || !isSane(envelope[i].y) || (i > 0 && envelope[i].x < envelope[i - 1].x)) return kPhraseFailed;
    }
    // What is sane in milliseconds fits here.
    const auto toSamples = [](double ms) { return static_cast<int64_t>(ms / 1000 * kSampleRate); };
    const int64_t skipped = toSamples(offset), rest = toSamples(cutoff), start = toSamples(position);
    const int64_t first = std::max<int64_t>(skipped, 0);
    const int64_t end = std::min<int64_t>(recording_count, rest < 0 ? first - rest : recording_count - rest);
    if (end <= first) return kPhraseEmpty;
    int32_t next = 0;
    for (int64_t i = 0; i < end - first; i++) {
        while (next < point_count && static_cast<double>(i) > envelope[next].x * kSampleRate / 1000) next++;
        if (next == point_count) break;
        const int64_t at = start + i;
        if (at < 0) continue;
        if (at >= sample_count) break;
        double gain = envelope[next].y;
        if (next > 0) {
            const PhraseEnvelopePoint a = envelope[next - 1], b = envelope[next];
            // The loop above leaves a.x < i <= b.x.
            gain = a.y + (b.y - a.y) * (static_cast<double>(i) * 1000 / kSampleRate - a.x) / (b.x - a.x);
        }
        samples[at] = static_cast<float>(recording[first + i] * gain);
    }
    return kPhraseOk;
}
