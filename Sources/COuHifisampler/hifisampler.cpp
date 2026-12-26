// Ported from OpenUtau's Classic/Hifisampler/HifiSampler.cs and HifiFeatures.cs, which is ported from hifisampler's
// backend/resampler.py (https://github.com/openhachimi/hifisampler), licensed under the Apache License 2.0; see LICENSE in
// this folder.
// Modified: translated from Python to C# for OpenUtau, from C# to Swift for autau, and from Swift to C++. Takes constant
// values instead of curves, analyzes only what a note needs, can read a part of a recording, and splits long notes for the
// vocoder, which someone else runs.
#include "ou_hifisampler.h"

#include <cstddef>
#include <memory>
#include <vector>

#include "attempt.h"
#include "mel.h"
#include "numbers.h"
#include "pieces.h"
#include "tension.h"
#include "timing.h"

namespace {

using namespace ou;

/// An hour.
constexpr int64_t kLongestRecording = 3600 * 44100;
constexpr int32_t kShortestPiece = 48;

/// Normally distributed values.
class NormalNoise {
public:
    explicit NormalNoise(uint32_t seed) : state_(seed) {}

    /// By the polar method of Marsaglia.
    float next() {
        if (hasSpare_) {
            hasSpare_ = false;
            return static_cast<float>(spare_);
        }
        while (true) {
            const double u = uniform() * 2 - 1, v = uniform() * 2 - 1;
            const double s = u * u + v * v;
            if (!(s < 1 && s > 0)) continue;
            const double factor = std::sqrt(-2 * std::log(s) / s);
            spare_ = v * factor;
            hasSpare_ = true;
            return static_cast<float>(u * factor);
        }
    }

private:
    uint64_t state_;
    double spare_ = 0;
    bool hasSpare_ = false;

    /// SplitMix64.
    double uniform() {
        state_ += 0x9E3779B97F4A7C15;
        uint64_t z = state_;
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EB;
        return static_cast<double>((z ^ (z >> 31)) >> 11) * 0x1p-53;
    }
};

float peakOf(const float *samples, int64_t count) {
    float peak = 0;
    for (int64_t i = 0; i < count; i++) peak = std::max(peak, std::abs(samples[i]));
    return peak;
}

bool areFinite(const float *samples, int64_t count) {
    return std::all_of(samples, samples + count, [](float sample) { return std::isfinite(sample); });
}

/// How much louder breathiness makes the noise.
double noiseGain(const OuHifisamplerNote &note) {
    const auto breathiness = static_cast<double>(clamp(note.breathiness, -100, 100));
    return breathiness > 0 ? 1 + 0.02 * breathiness : 1 + 0.01 * breathiness;
}

double voicingGain(const OuHifisamplerNote &note) { return static_cast<double>(note.voicing) / 100; }

bool isTrack(const double *values, int32_t count) { return count >= 0 && (count == 0 || values); }

/// Whether its fields fit together. Those with a range are clamped to it where they are used.
bool isUsable(const OuHifisamplerNote &note) {
    if (note.count < 0 || note.start < 0 || note.length < 0 || (note.count > 0 && !note.samples)) return false;
    const int64_t length = note.length > 0 ? note.length : note.count;
    if (static_cast<int64_t>(note.start) + note.count > length || length > kLongestRecording) return false;
    if (note.bendCount < 0 || (note.bendCount > 0 && !note.bends)) return false;
    if (!(note.bendInterval > 0) || !std::isfinite(note.bendInterval) || !std::isfinite(note.cutoff)) return false;
    if (!std::isfinite(note.peak) || !std::isfinite(note.changedPeak)) return false;
    if (!isTrack(note.tensionF0, note.tensionF0Count) || !isTrack(note.levelF0, note.levelF0Count)) return false;
    return areFinite(note.samples, note.count) && (!note.harmonic || areFinite(note.harmonic, note.count));
}

/// What to multiply the audio by for the `P` flag.
/// - Parameter voicedRatio: how much of it is voiced. The peak of the file counts for what is mostly not.
double levelingGain(double peak, double filePeak, double voicedRatio, int32_t amount) {
    const double weight = 1 / (1 + std::exp(5 - 10 * voicedRatio));
    peak = peak * weight + filePeak * (1 - weight);
    return peak == 0 ? 1 : std::pow(0.5 / peak, static_cast<double>(amount) * 0.01);
}

}  // namespace

struct OuHifisampler {
    std::vector<float> mel;
    std::vector<Piece> pieces;
    std::vector<bool> isDone;
    std::vector<float> audio;
    /// What the recording was made quieter by for the vocoder.
    float scale = 1;
    /// Which part of the audio is the note, and how much of it the wavtool keeps.
    int64_t begin = 0, end = 0, kept = 0;
    int32_t normalize = 0, volume = 100;
    double filePeak = 0, voicedRatio = 0;

    OuHifisamplerStatus prepare(const OuHifisamplerNote &note);

private:
    std::vector<float> voice(const OuHifisamplerNote &note, const Recording &recording, const NoteTiming &timing) const;
};

/// The recording with the breathiness, voicing and tension of the note. Empty when they change nothing.
std::vector<float> OuHifisampler::voice(const OuHifisamplerNote &note, const Recording &recording, const NoteTiming &timing) const {
    const double noise = noiseGain(note), voicing = voicingGain(note);
    std::vector<float> result;
    if (!OuHifisamplerNeedsHarmonic(&note)) {
        if (noise == 1) return result;
        result.resize(recording.count);
        for (int64_t i = 0; i < recording.count; i++) result[i] = static_cast<float>(static_cast<double>(recording.samples[i]) * noise);
        return result;
    }
    result.resize(recording.count);
    for (int64_t i = 0; i < recording.count; i++) result[i] = static_cast<float>(static_cast<double>(note.harmonic[i]) * voicing);
    if (note.tension != 0) {
        const std::vector<double> tones = timing.sourceTones(NotePitch::bent(note), note.tone, note.bendInterval / 1000);
        Recording voiced = recording;
        voiced.samples = result.data();
        result = applyTension(voiced, {note.tensionF0, note.tensionF0Count, note.tensionF0Start}, clamp(note.tension, -100, 100),
                              [&](int64_t sample) { return NotePitch::frequency(valueAt(tones, sample)); });
    }
    for (int64_t i = 0; i < recording.count; i++) {
        result[i] = static_cast<float>(noise * static_cast<double>(recording.samples[i] - note.harmonic[i]) + static_cast<double>(result[i]));
    }
    return result;
}

OuHifisamplerStatus OuHifisampler::prepare(const OuHifisamplerNote &note) {
    if (!isUsable(note)) return OU_HIFISAMPLER_BAD_NOTE;
    Recording recording = {note.samples, note.count, note.start, note.length > 0 ? note.length : note.count};
    const int64_t sourceFrames = recording.length / kOriginHop;
    if (sourceFrames <= 1) return OU_HIFISAMPLER_TOO_SHORT_RECORDING;
    const NoteTiming timing(note, sourceFrames);
    if (timing.status != OU_HIFISAMPLER_OK) return timing.status;
    if (timing.times.empty()) return OU_HIFISAMPLER_OK;
    if (OuHifisamplerNeedsHarmonic(&note) && !note.harmonic) return OU_HIFISAMPLER_NO_HARMONIC;

    const float peak = note.peak >= 0 ? note.peak : peakOf(note.samples, note.count);
    std::vector<float> samples = voice(note, recording, timing);
    float waveMax = note.changedPeak;
    if (waveMax < 0) {
        if (samples.empty()) waveMax = peak;
        else if (note.peak >= 0 && !OuHifisamplerNeedsHarmonic(&note)) waveMax = static_cast<float>(static_cast<double>(peak) * noiseGain(note));
        else waveMax = peakOf(samples.data(), recording.count);
    } else if (!samples.empty()) {
        // The caller may only know it roughly, and the whole recording cannot have a lower peak than the part that is here.
        waveMax = std::max(waveMax, peakOf(samples.data(), recording.count));
    }
    if (waveMax >= 0.5f) {
        scale = 0.5f / waveMax;
        if (samples.empty()) samples.assign(note.samples, note.samples + note.count);
        for (float &sample : samples) sample *= scale;
    }
    if (!samples.empty()) recording.samples = samples.data();

    // Only the frames of the recording that the note uses.
    const std::vector<double> &times = timing.times;
    const int64_t first = timing.interval(times.front()).index, last = timing.interval(times.back()).index + 1;
    const std::vector<float> source = melSpectrogram(recording, first, last - first + 1, -0.12 * clamp(note.gender, -100, 100));
    mel.reserve(times.size() * kBands);
    for (const double time : times) {
        const NoteTiming::Interval interval = timing.interval(time);
        const float *row = source.data() + (interval.index - first) * kBands;
        for (int64_t band = 0; band < kBands; band++) {
            const double low = row[band], high = row[band + kBands];
            mel.push_back(static_cast<float>((high - low) * interval.fraction + low));
        }
    }
    // Slow parts would sound like a machine otherwise.
    const double hop = static_cast<double>(kHop) / kSampleRate;
    if (note.seed != 0) {
        NormalNoise noise(note.seed);
        for (size_t j = 0; j + 1 < times.size(); j++) {
            if (!(times[j + 1] - times[j] <= 0.5 * hop)) continue;
            for (int64_t band = 0; band < kBands; band++) mel[j * kBands + band] += noise.next() * 0.1f;
        }
    }

    const NotePitch pitch(note, timing.newStart);
    std::vector<float> f0(times.size());
    for (size_t i = 0; i < f0.size(); i++) f0[i] = static_cast<float>(NotePitch::frequency(pitch.at(static_cast<double>(i) * hop)));
    pieces = split(f0, note.longestPiece <= 0 ? INT64_MAX : std::max(note.longestPiece, kShortestPiece));
    isDone.assign(pieces.size(), false);

    const auto count = static_cast<int64_t>(f0.size()) * kHop;
    audio.resize(count);
    begin = clamp<int64_t>(toInteger(timing.newStart * kSampleRate), 0, count);
    end = clamp<int64_t>(toInteger(timing.newEnd * kSampleRate), begin, count);
    kept = std::min(end - begin, toInteger(timing.length * kSampleRate));
    filePeak = peak;
    volume = note.volume;
    normalize = clamp(note.normalize, 0, 100);
    const double levelHop = 441;
    if (normalize != 0) voicedRatio = timing.voicedRatio({note.levelF0, note.levelF0Count, note.levelF0Start}, levelHop / kSampleRate);
    return OU_HIFISAMPLER_OK;
}

void OuHifisamplerNoteInit(OuHifisamplerNote *note) {
    *note = {};
    note->peak = note->changedPeak = -1;
    note->velocity = note->volume = note->voicing = 100;
    note->bendInterval = 5;
    note->seed = 1;
    note->longestPiece = 256;
}

#if defined(__wasm32__)
// The header tells these to whoever writes them from JavaScript.
static_assert(sizeof(OuHifisamplerNote) == 168 && offsetof(OuHifisamplerNote, offset) == 32 && offsetof(OuHifisamplerNote, velocity) == 64 &&
              offsetof(OuHifisamplerNote, bends) == 96 && offsetof(OuHifisamplerNote, tensionF0) == 112 && offsetof(OuHifisamplerNote, seed) == 136);
#endif

int32_t OuHifisamplerNeedsHarmonic(const OuHifisamplerNote *note) { return note->tension != 0 || noiseGain(*note) != voicingGain(*note); }

OuHifisampler *OuHifisamplerCreate(const OuHifisamplerNote *note, int32_t *status) {
    std::unique_ptr<OuHifisampler> sampler;
    OuHifisamplerStatus result = OU_HIFISAMPLER_NO_MEMORY;
    attempt([&] {
        sampler = std::make_unique<OuHifisampler>();
        result = sampler->prepare(*note);
    });
    if (status) *status = result;
    return result == OU_HIFISAMPLER_OK ? sampler.release() : nullptr;
}

int32_t OuHifisamplerPieceCount(const OuHifisampler *sampler) { return static_cast<int32_t>(sampler->pieces.size()); }

int32_t OuHifisamplerFrameCount(const OuHifisampler *sampler, int32_t piece) {
    if (piece < 0 || piece >= OuHifisamplerPieceCount(sampler)) return 0;
    return static_cast<int32_t>(sampler->pieces[piece].f0.size());
}

const float *OuHifisamplerMel(const OuHifisampler *sampler, int32_t piece) {
    if (OuHifisamplerFrameCount(sampler, piece) == 0) return nullptr;
    return sampler->mel.data() + sampler->pieces[piece].from * kBands;
}

const float *OuHifisamplerF0(const OuHifisampler *sampler, int32_t piece) {
    if (OuHifisamplerFrameCount(sampler, piece) == 0) return nullptr;
    return sampler->pieces[piece].f0.data();
}

int32_t OuHifisamplerAddWaveform(OuHifisampler *sampler, int32_t index, const float *waveform, int32_t count) {
    const int32_t frames = OuHifisamplerFrameCount(sampler, index);
    if (frames == 0 || count != frames * kHop || !areFinite(waveform, count)) return 0;
    const Piece &piece = sampler->pieces[index];
    std::copy(waveform + (piece.begin - piece.from) * kHop, waveform + (piece.end - piece.from) * kHop, sampler->audio.begin() + piece.begin * kHop);
    sampler->isDone[index] = true;
    return 1;
}

int32_t OuHifisamplerFinish(OuHifisampler *sampler) {
    if (!std::all_of(sampler->isDone.begin(), sampler->isDone.end(), [](bool done) { return done; })) return -1;
    // The note goes to the front of the audio.
    std::vector<float> &audio = sampler->audio;
    const int64_t count = sampler->end - sampler->begin;
    for (int64_t i = 0; i < count; i++) {
        audio[i] = static_cast<float>(static_cast<double>(audio[sampler->begin + i]) / static_cast<double>(sampler->scale));
    }
    if (sampler->normalize != 0) {
        const double gain = levelingGain(peakOf(audio.data(), sampler->kept), sampler->filePeak, sampler->voicedRatio, sampler->normalize);
        for (int64_t i = 0; i < count; i++) audio[i] = static_cast<float>(static_cast<double>(audio[i]) * gain);
    }
    const double loudest = peakOf(audio.data(), sampler->kept);
    if (loudest > 1) {
        for (int64_t i = 0; i < count; i++) audio[i] = static_cast<float>(static_cast<double>(audio[i]) / loudest);
    }
    const double volume = static_cast<double>(sampler->volume) / 100;
    for (int64_t i = 0; i < count; i++) audio[i] = static_cast<float>(static_cast<double>(audio[i]) * volume);
    return static_cast<int32_t>(count);
}

const float *OuHifisamplerSamples(const OuHifisampler *sampler) { return sampler->audio.data(); }

void OuHifisamplerFree(OuHifisampler *sampler) { delete sampler; }

int32_t OuTension(const float *harmonic, int32_t count, const double *f0, int32_t f0Count, double tension, const double *target, float *output) {
    if (count < 0 || count > kLongestRecording || !isTrack(f0, f0Count) || !std::isfinite(tension) || !areFinite(harmonic, count)) return 0;
    return attempt([&] {
        const PitchTrack track = {f0, f0Count, 0};
        const PitchTrack sung = {target ? target : f0, f0Count, 0};
        const std::vector<float> result = applyTension({harmonic, count, 0, count}, track, clamp(tension, -100.0, 100.0),
                                                       [&](int64_t sample) { return sung.at(sample / kTensionHop); });
        std::copy(result.begin(), result.end(), output);
    });
}
