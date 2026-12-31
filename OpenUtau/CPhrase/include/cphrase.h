#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

// Makes phrases as WORLDLINE-R and R1.1 of OpenUtau do: parts of recordings are analyzed, stretched, cross-faded as WORLD
// features, and synthesized in one go. All audio is mono, at 44100 Hz, and all times are in milliseconds.
//
//     Phrase *phrase = PhraseCreate(441, 0);
//     for (each segment, in order) {
//         PhraseRange range;
//         if (PhraseFindRange(&source, &segment, &range) != kPhraseOk) ...
//         // Worth keeping for other segments with the same source and range: this is what takes the most time.
//         float *analysis = malloc(PhraseAnalysisSize(&source, &range) * sizeof(float));
//         PhraseAnalyze(&source, &range, analysis);
//         PhraseAdd(phrase, &source, &segment, &range, analysis);
//     }
//     PhraseSetPitch(phrase, f0, count);
//     float *output = malloc(PhraseSampleCount(phrase) * sizeof(float));
//     PhraseSynthesize(phrase, 0.5, 1, 0, output);
//     PhraseFree(phrase);
//
// Every function can be called from any thread, but one `Phrase` only from one at a time. The library keeps no pointers to
// what it is given.

enum { kPhraseBins = 1025 };

typedef enum PhraseResult {
    kPhraseOk = 1,
    // The segment leaves nothing of the recording.
    kPhraseEmpty = 0,
    // Not all of what the segment uses is in the part of the recording that was given.
    kPhraseMissing = -1,
    // Values that are not finite or out of any range, a range of another segment, or no memory.
    kPhraseFailed = -2,
} PhraseResult;

// A recording, or a part of it. A frame is `hop_size` samples long: 441 for WORLDLINE-R, 220 for R1.1.
typedef struct PhraseSource {
    const float *samples;
    // The harmonic part of the samples, for R1.1. NULL for R.
    const float *harmonics;
    // For each frame; 0 where unvoiced.
    const double *f0;
    // The mean of the voiced frames of the whole recording; 0 when there are none.
    double average_f0;
    int32_t hop_size;
    // Where the samples and the pitch given here start.
    int32_t first_frame;
    int32_t sample_count;
    int32_t frame_count;
    // Of the whole recording.
    int32_t total_samples;
    int32_t total_frames;
    float peak;
} PhraseSource;

typedef struct PhraseSegment {
    // In the recording, as in oto.ini. A negative cutoff counts from the offset, others from the end.
    double offset, consonant, cutoff;
    // What to leave out at the start of the stretched sound, and the length to stretch to with it.
    double skip, stretched_length;
    // Where it goes in the phrase.
    double position, length, fade_in, fade_out;
    // As the engine takes them: 0.5 changes nothing.
    double gender, breathiness;
    // Percent. `normalize` is the flag P, `modulation` how much of the recording's own ups and downs of pitch to keep.
    int32_t velocity, volume, normalize, modulation;
} PhraseSegment;

// Frames of the whole recording, and what its samples are multiplied by.
typedef struct PhraseRange {
    int32_t from, to;
    float gain;
} PhraseRange;

PhraseResult PhraseFindRange(const PhraseSource *source, const PhraseSegment *segment, PhraseRange *range);

// Values in an analysis: kPhraseBins for each frame of the spectrum, then of the aperiodicity, then, with harmonics, of the
// spectrum of the harmonic part. 0 for a range that is not in the source.
int64_t PhraseAnalysisSize(const PhraseSource *source, const PhraseRange *range);
PhraseResult PhraseAnalyze(const PhraseSource *source, const PhraseRange *range, float *analysis);

// To cache the glottal shape with a harmonic analysis, supply an extra buffer of range->to - range->from
// doubles. Keep it with that analysis, including the same source pitches. NULL gives the usual analysis.
PhraseResult PhraseAnalyzeWithRd(const PhraseSource *source, const PhraseRange *range, float *analysis, double *rd);

typedef struct Phrase Phrase;

// Returns NULL for a hop size out of 64...2048, or 64...1024 with harmonics, or when there is no memory. With `has_harmonics`,
// all sources need them, and without it none can have them.
Phrase *PhraseCreate(int32_t hop_size, int32_t has_harmonics);

// Optional on an empty phrase. Pass the maximum position + length in milliseconds to avoid
// reallocating while adding segments. The frame count stays zero and longer phrases still grow.
PhraseResult PhraseReserve(Phrase *phrase, double end_ms);

// Cross-fades the segment with what is there. The phrase stays as it was when this fails.
PhraseResult PhraseAdd(Phrase *phrase, const PhraseSource *source, const PhraseSegment *segment, const PhraseRange *range, const float *analysis);

// Pass the Rd values from PhraseAnalyzeWithRd, or NULL to estimate them here.
PhraseResult PhraseAddWithRd(Phrase *phrase, const PhraseSource *source, const PhraseSegment *segment, const PhraseRange *range,
                             const float *analysis, const double *rd);

// For CLASSIC, where each note is synthesized on its own: puts frames of the stretched sound into an empty phrase, without a
// fade. Those before its start and after its end repeat the outermost ones. What the segment says about its place in the
// phrase is not used, and neither is `skip`. For the sound of CLASSIC, pass volume 100, normalize 0 and modulation 0.
PhraseResult PhraseSetNote(Phrase *phrase, const PhraseSource *source, const PhraseSegment *segment, const PhraseRange *range,
                           const float *analysis, int32_t first_frame, int32_t frame_count);

// Pass the Rd values from PhraseAnalyzeWithRd, or NULL to estimate them here.
PhraseResult PhraseSetNoteWithRd(Phrase *phrase, const PhraseSource *source, const PhraseSegment *segment, const PhraseRange *range,
                                 const float *analysis, const double *rd, int32_t first_frame, int32_t frame_count);

// Puts the pitch in Hz of each frame on the voiced ones; the last value holds for the rest. To call once, after all segments:
// it also completes the last frame. Nothing can be added after it.
PhraseResult PhraseSetPitch(Phrase *phrase, const double *f0, int32_t count);

// What changes over time, for each frame: added to what the segments and PhraseSynthesize say, in the same units, so 0 changes
// nothing. NULL for what does not change.
typedef struct PhraseCurves {
    const double *gender, *breathiness, *tension, *voicing;
} PhraseCurves;

// To call at most once, after all segments (before or after PhraseSetPitch). Nothing can be added after it. The last value holds
// for the rest. The sums are kept from 0 to 1.
PhraseResult PhraseSetCurves(Phrase *phrase, const PhraseCurves *curves, int32_t count);

int32_t PhraseFrameCount(const Phrase *phrase);
// 0 where unvoiced. Stays until the phrase is changed.
const double *PhraseF0(const Phrase *phrase);

int32_t PhraseSampleCount(const Phrase *phrase);
// `tension` and `voicing` are from 0 to 1; 0.5 and 1 change nothing. In R, tension tilts the spectrum. In R1.1, it makes the
// glottal source of the harmonic part tenser or laxer, for what was found of it in the recordings; as in OpenUtau, that leaves
// pitches below about 65 Hz alone. `seed` is for the noise of R1.1. Writes PhraseSampleCount values.
PhraseResult PhraseSynthesize(const Phrase *phrase, double tension, double voicing, uint64_t seed, float *output);

void PhraseFree(Phrase *phrase);

// Multiplies audio with gains, in a straight line from each to the next: gains[i] at sample ends[i - 1] (0 for the first),
// gains[i + 1] at ends[i]. The last gain holds. `ends` are in order; those outside the audio are fine, and count as its start or
// end.
PhraseResult PhraseApplyGains(float *samples, int32_t sample_count, const float *gains, const int32_t *ends, int32_t gain_count);

typedef struct PhraseEnvelopePoint {
    // Milliseconds from the start of the sound, not less than that of the point before, and what to multiply with.
    double x, y;
} PhraseEnvelopePoint;

// Puts a part of a recording into the audio of a phrase as it is, for breaths and other sounds that are not to be stretched
// ("direct" of OpenUtau). It takes the place of what is there, up to where the part, the audio or the envelope ends. Add a
// segment with volume 0 for it, so that the phrase has room and the sounds next to it keep their fades. `offset` and `cutoff` are
// as in PhraseSegment, and `position` is where it starts in the phrase, in milliseconds.
PhraseResult PhraseApplyDirect(float *samples, int32_t sample_count, const float *recording, int32_t recording_count, double offset,
                               double cutoff, double position, const PhraseEnvelopePoint *envelope, int32_t point_count);

enum { kPhraseBlendHop = 512 };

// Blends two renderings of a phrase, such as with another voice colour, into one voice (the cross-synthesis of OpenUtau, for its
// XSY curves): the loudness of each frequency goes from that of `a` to that of `b`, while the phases stay those of `a`. The two
// need the same timing and pitch. ratios[i] is for the 2048 samples from i * kPhraseBlendHop on, from 0 for `a` to 1 for `b`; the
// last one holds, and values out of that range count as its ends. Where all ratios are below 0.01 or above 0.99, or none are
// given, the output is `a` or `b` as it is.
//
// Silence follows the shorter one. Writes as many samples as the longer one has. `output` can be `a` or `b`, and stays as it was
// when this fails, which it does for values that are not finite. As in OpenUtau, blended frames are 1.6 dB quieter than others, and
// the samples after the last whole frame, 511 at most, are silent.
PhraseResult PhraseBlend(const float *a, int32_t a_count, const float *b, int32_t b_count, const float *ratios, int32_t ratio_count,
                         float *output);

#ifdef __cplusplus
}
#endif
