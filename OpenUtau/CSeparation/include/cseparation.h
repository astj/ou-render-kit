#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

// Finds the harmonic part of a recording of a voice with the network hnsep, as OpenUtau does: everything but the network,
// which the caller runs. The noise is what is left of the recording. All audio is mono, at 44100 Hz.
//
//     Separation *separation = SeparationCreate(samples, count, 0);
//     for (int32_t i = 0; i < SeparationPieceCount(separation); i++) {
//         const float *spectrum = SeparationSpectrum(separation, i);
//         // Run the network with it, and give what it returns to SeparationApplyMask.
//     }
//     // Use SeparationHarmonic.
//     SeparationFree(separation);
//
// Every function can be called from any thread, but one `Separation` only from one at a time.

enum { kSeparationBins = 1025 };

typedef struct Separation Separation;

// `longest_piece` is how many samples to give the network at a time; 0 for any number, as OpenUtau does. Longer recordings
// are split, for the memory that the network takes: some 500 MB for 278016 samples. That makes a difference, mostly in
// consonants, since the network goes by all it hears. No less than 67584.
//
// Returns NULL for samples that are not finite, for more than an hour, or when there is no memory. The samples have to stay
// valid during the call only.
Separation *SeparationCreate(const float *samples, int32_t count, int32_t longest_piece);

// How many times to run the network. 0 for no samples.
int32_t SeparationPieceCount(const Separation *separation);

// A multiple of 32. The spectrum and the mask of a piece have 2 * kSeparationBins * frames values.
int32_t SeparationFrameCount(const Separation *separation, int32_t piece);

// What the network takes, [2, kSeparationBins, frames]: the real parts, then the imaginary ones. Stays until this is called
// for another piece. NULL when there is no memory.
const float *SeparationSpectrum(Separation *separation, int32_t piece);

// Takes what the network returned for the piece that SeparationSpectrum was called for last, laid out in the same way.
// Returns 1, or 0 when it has another number of values, when some are not finite, or when there is no memory.
int32_t SeparationApplyMask(Separation *separation, int32_t piece, const float *mask, int32_t count);

// As many samples as there were. Silent for the pieces without a mask. Stays until SeparationFree.
const float *SeparationHarmonic(const Separation *separation);

void SeparationFree(Separation *separation);

#ifdef __cplusplus
}
#endif
