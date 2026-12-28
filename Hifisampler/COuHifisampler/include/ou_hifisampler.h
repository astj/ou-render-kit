#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/// Turns part of a recording into a note, as OpenUtau's resampler Hifisampler does: everything but the neural networks,
/// which the caller runs. All audio is mono, at 44100 Hz.
///
///     OuHifisampler *sampler = OuHifisamplerCreate(&note, &status);
///     for (int32_t i = 0; i < OuHifisamplerPieceCount(sampler); i++) {
///         // Run the vocoder pc-nsf-hifigan (hop 512, 128 bands) with OuHifisamplerMel and OuHifisamplerF0,
///         // and give what it returns to OuHifisamplerAddWaveform.
///     }
///     int32_t count = OuHifisamplerFinish(sampler);
///     // Use OuHifisamplerSamples.
///     OuHifisamplerFree(sampler);
///
/// Every function can be called from any thread, but one `OuHifisampler` only from one at a time.

typedef enum OuHifisamplerStatus {
    OU_HIFISAMPLER_OK = 0,
    OU_HIFISAMPLER_CUTOFF_BEFORE_OFFSET = 1,
    OU_HIFISAMPLER_OFFSET_EXCEEDS_DURATION = 2,
    OU_HIFISAMPLER_CONSONANT_EXCEEDS_CUTOFF = 3,
    OU_HIFISAMPLER_TOO_SHORT_RECORDING = 4,
    /// Nothing goes above 20 minutes.
    OU_HIFISAMPLER_TOO_LONG_NOTE = 5,
    /// See `OuHifisamplerNeedsHarmonic`.
    OU_HIFISAMPLER_NO_HARMONIC = 6,
    /// Values that are not finite, or that contradict each other.
    OU_HIFISAMPLER_BAD_NOTE = 7,
    OU_HIFISAMPLER_NO_MEMORY = 8,
} OuHifisamplerStatus;

/// What to make. Start with `OuHifisamplerNoteInit`. The pointers have to stay valid during the call only.
///
/// The offsets in brackets are for WebAssembly, where it has 168 bytes.
typedef struct OuHifisamplerNote {
    /// The recording, or the part of it from `start` on. [0]
    const float *samples;
    /// Its harmonic part, just as many. Only when `OuHifisamplerNeedsHarmonic`. [4]
    const float *harmonic;
    /// How many samples there are. [8]
    int32_t count;

    /// For a part of a recording: where it starts. [12]
    ///
    /// The part has to go 100 ms beyond the note on both sides, at a velocity of 100 or more and a gender of 0 or more;
    /// 120 ms at a gender of -100, and 60 ms more with tension. At a velocity of 200, the side of the consonant takes 70 ms
    /// more. Where the recording ends before that, the part has to go right to the end. What is missing counts as silence.
    int32_t start;
    /// How many samples the whole recording has; 0 when `samples` has them all. [16]
    int32_t length;
    /// The highest absolute value of the whole recording; negative to take that of `samples`. [20]
    float peak;
    /// The same after tension, breathiness and voicing were applied to all of it; negative to work it out from `samples`.
    /// An estimate will do: where `samples` turn out to be louder, their peak is taken. With curves that change, a part comes
    /// out as the whole does only with this. [24]
    float changedPeak;

    /// The `e` flag: anything but 0 repeats the vowel forwards and backwards, rather than stretching it. [28]
    int16_t loop;
    /// The `A` flag, from -100 to 100, with 0 for no change: gets louder while the pitch rises and quieter while it falls, or
    /// the other way around below 0. For vibrato. [30]
    int16_t amplitudeModulation;

    /// From the oto entry, in milliseconds from the start of the recording. The cutoff counts from the offset when it is
    /// negative, and from the end of the recording otherwise. [32, 40, 48]
    double offset;
    double consonant;
    double cutoff;
    /// How much audio the wavtool needs, in milliseconds. [56]
    double duration;

    /// Percent. [64, 68]
    int32_t velocity;
    int32_t volume;
    /// The `P` flag, from 0 to 100. [72]
    int32_t normalize;
    /// The `g` flag, `Mt` and `Mb`: from -100 to 100, with 0 for no change. [76, 80, 84]
    int32_t gender;
    int32_t tension;
    int32_t breathiness;
    /// `Mv`: from 0 to 100, with 100 for no change. [88]
    int32_t voicing;

    /// A MIDI note number. [92]
    int32_t tone;
    /// How far the pitch is from the tone, in cents, every `bendInterval` milliseconds from the start of the audio. Can be
    /// NULL. [96, 100, 104]
    const int32_t *bends;
    int32_t bendCount;
    double bendInterval;

    /// The pitch of the recording in Hz, 0 where unvoiced; one value for every 256 samples. Only for tension. The first
    /// value is number `tensionF0Start` of those of the whole recording. [112, 116, 120]
    const double *tensionF0;
    int32_t tensionF0Count;
    int32_t tensionF0Start;
    /// The same with a value for every 441 samples. Only for `normalize`; all is unvoiced without it. [124, 128, 132]
    const double *levelF0;
    int32_t levelF0Count;
    int32_t levelF0Start;

    /// Slow parts get some noise, which keeps them from sounding like a machine. The same seed makes the same noise, and 0
    /// makes none. OpenUtau has other noise each time. [136]
    uint32_t seed;
    /// How many frames to give the vocoder at a time; 0 for any number. It takes some 200 MB for 256. No less than 48. [140]
    int32_t longestPiece;

    /// What changes over the note: OpenUtau's curves GENC, TENC, BREC, VOIC and GRWC, `curveCount` values each on the grid of
    /// `bends`, of which the last one holds. In the units of the fields above, with 0 for no change, but 100 for `voicing`. NULL
    /// for those that do not change. [144, 148, 152, 156, 160, 164]
    ///
    /// They add to the fields: `gender + genderCurve[i]`, kept from -100 to 100, and `voicing + voicingCurve[i] - 100`, kept from
    /// 0 to 100. OpenUtau does so in its resampler worldline, while its Hifisampler has the curves only.
    const float *genderCurve;
    const float *tensionCurve;
    const float *breathinessCurve;
    const float *voicingCurve;
    /// From 0 to 100. A rough voice, made after the vocoder.
    const float *growlCurve;
    int32_t curveCount;
} OuHifisamplerNote;

/// Sets everything to what changes nothing: a velocity, volume and voicing of 100, a seed of 1, pieces of 256 frames, a
/// `bendInterval` of 5, peaks that are not known, and 0 for the rest.
void OuHifisamplerNoteInit(OuHifisamplerNote *note);

/// Whether the note needs `harmonic`: with tension, or when breathiness and voicing do not change both parts alike, at any
/// point of the curves. The network hnsep makes it.
int32_t OuHifisamplerNeedsHarmonic(const OuHifisamplerNote *note);

typedef struct OuHifisampler OuHifisampler;

/// Does everything that comes before the vocoder. Returns NULL when the note cannot be made.
/// - Parameter status: an `OuHifisamplerStatus`. Can be NULL.
OuHifisampler *OuHifisamplerCreate(const OuHifisamplerNote *note, int32_t *status);

/// How many times to run the vocoder. More than once for long notes. Can be 0.
int32_t OuHifisamplerPieceCount(const OuHifisampler *sampler);
int32_t OuHifisamplerFrameCount(const OuHifisampler *sampler, int32_t piece);
/// Natural logarithms of the magnitudes in 128 mel bands, one frame after the other. Stays until `OuHifisamplerFree`.
const float *OuHifisamplerMel(const OuHifisampler *sampler, int32_t piece);
/// In Hz, one for each frame. Stays until `OuHifisamplerFree`.
const float *OuHifisamplerF0(const OuHifisampler *sampler, int32_t piece);

/// Takes what the vocoder returned for a piece. The order of the pieces does not matter.
/// - Returns: 1, or 0 when it is not 512 finite samples for each frame.
int32_t OuHifisamplerAddWaveform(OuHifisampler *sampler, int32_t piece, const float *waveform, int32_t count);

/// Does everything that comes after the vocoder. Call it once.
/// - Returns: how many samples the note has, or -1 when a piece is missing.
int32_t OuHifisamplerFinish(OuHifisampler *sampler);

/// The note, for `OuQuantize` and a wavtool. Stays until `OuHifisamplerFree`.
const float *OuHifisamplerSamples(const OuHifisampler *sampler);

void OuHifisamplerFree(OuHifisampler *sampler);

/// Changes the tension of a whole recording, for example to find out its `changedPeak`.
/// - Parameters:
///   - harmonic: the harmonic part of the recording.
///   - f0: its pitch, one value for every 256 samples.
///   - tension: from -100 to 100.
///   - target: the pitch to sing it at, as many values as `f0`; NULL for the same.
///   - output: `count` samples. Can be `harmonic`.
/// - Returns: 1, or 0 for values that are not finite, or when there is no memory.
int32_t OuTension(const float *harmonic, int32_t count, const double *f0, int32_t f0Count, double tension, const double *target,
                  float *output);

#ifdef __cplusplus
}
#endif
