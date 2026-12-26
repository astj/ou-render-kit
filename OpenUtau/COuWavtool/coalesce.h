// Ported from OpenUtau (MIT, Copyright (c) 2014 StAkira): Classic/SharpWavtoolCoalesce.cs
#pragma once

#include <cstdint>
#include <vector>

#include "ou_wavtool.h"

namespace ou {

/// Works on the end of the phrase so far and one new note at a time. The envelope stays in place when the audio is moved
/// to match the note before.
class Coalesce {
public:
    void add(const OuWavtoolNote &note, const float *samples, int64_t count, std::vector<float> &output);

    /// Rounds off peaks above 0.95.
    static void softClip(std::vector<float> &samples);

private:
    int64_t previousActiveEnd_ = 0;
    int64_t previousFadeEnd_ = 0;
};

/// How far ahead to read the samples for their wave to match the overlap, which they start in at `start`.
int64_t phaseLag(const float *overlap, int64_t overlapCount, const float *samples, int64_t count, int64_t start);

/// Samples in one period of a voice; 0 when there is no clear one.
int64_t period(const float *samples, int64_t count, double threshold);

/// Gives both sides of a fade the timbre in between.
void morph(float *output, float *note, int64_t count);

}  // namespace ou
