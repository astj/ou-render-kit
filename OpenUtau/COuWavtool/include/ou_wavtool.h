#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/// Puts the notes of a phrase together, as the wavtools of OpenUtau's CLASSIC renderer do. All audio is mono, at 44100 Hz.
/// Every function can be called from any thread, but one `OuWavtool` only from one at a time.

typedef enum OuWavtoolKind {
    /// Moves notes a little, so that their waves line up where they overlap.
    OU_WAVTOOL_CONVERGENCE = 0,
    /// Moves the sound of notes in place, and also goes from one timbre to the next.
    OU_WAVTOOL_COALESCE = 1,
    OU_WAVTOOL_SIMPLE = 2,
} OuWavtoolKind;

typedef struct OuEnvelopePoint {
    /// In samples from the first one of the note's audio. Never less than that of the point before.
    float x;
    /// What to multiply the audio with.
    float y;
} OuEnvelopePoint;

/// Offsets for WebAssembly: 0 offset, 4 skip, 8 envelope, 48 frequencies; 64 bytes in all.
typedef struct OuWavtoolNote {
    /// Where the first sample of the audio goes, from the start of the phrase. Can be negative.
    int32_t offset;
    /// How much of the audio is there only for the resampler, before the note starts.
    int32_t skip;
    OuEnvelopePoint envelope[5];
    /// Only for convergence: the pitch in Hz at the positions that `OuWavtoolFrequencyPositions` gives.
    double frequencies[2];
} OuWavtoolNote;

/// Where in the phrase, in samples from its start, convergence has to know the pitch. Uses all of the note but its
/// frequencies.
///
/// OpenUtau makes milliseconds of such a position in single precision: `(float)position / 44100 * 1000`. The phase is
/// counted from the start of the phrase, so that a slightly different pitch can make for another phase.
/// - Parameter count: how many samples the resampler was asked for.
void OuWavtoolFrequencyPositions(const OuWavtoolNote *note, int32_t count, int32_t positions[2]);

typedef struct OuWavtool OuWavtool;

/// Starts a phrase. Returns NULL when there is no such wavtool, or no memory.
OuWavtool *OuWavtoolCreate(OuWavtoolKind kind);

/// Adds the next note.
///
/// As in OpenUtau, a note that ends before the ones so far cuts off what they have after it, except with coalesce.
/// - Parameter samples: what the resampler made, after `OuQuantize`. Not changed.
/// - Returns: 1, or 0 when nothing was added: for values that are not finite, notes that are over an hour into the phrase
///   or as long, or when there is no memory. In WebAssembly, the program ends when there is none.
int32_t OuWavtoolAdd(OuWavtool *tool, const OuWavtoolNote *note, const float *samples, int32_t count);

/// Ends the phrase and returns how many samples it has. Call it once, after the last note.
int32_t OuWavtoolFinish(OuWavtool *tool);

/// The audio of the phrase, which stays until `OuWavtoolFree`.
const float *OuWavtoolSamples(const OuWavtool *tool);

void OuWavtoolFree(OuWavtool *tool);

/// Rounds samples as OpenUtau does when it hands them from the resampler to the wavtool in a file of 16 bits. Not to be
/// done twice. What is not finite gets silent.
void OuQuantize(float *samples, int32_t count);

#ifdef __cplusplus
}
#endif
