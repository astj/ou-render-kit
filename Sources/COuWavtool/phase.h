// Ported from OpenUtau (MIT, Copyright (c) 2014 StAkira): Classic/SharpWavtool.cs
#pragma once

#include <cstdint>
#include <optional>

#include "ou_wavtool.h"

namespace ou {

/// Where one of the two fades of a note is measured.
struct PhaseWindow {
    int64_t start;
    /// Of the middle, from the start of the note's audio.
    int64_t middle;

    /// - Parameters:
    ///   - side: 0 for the head and 1 for the tail.
    ///   - count: how many samples the resampler was asked for.
    PhaseWindow(const OuWavtoolNote &note, int side, int64_t count);

    /// The phase of the note there, against a wave of the frequency that starts with the phrase.
    std::optional<double> phase(const float *samples, int64_t count, int64_t offset, double frequency) const;
};

/// How far to move each note of a phrase.
class PhaseAlignment {
public:
    int64_t shift(const OuWavtoolNote &note, const float *samples, int64_t count);

private:
    std::optional<double> tail_;
    /// Of the note before, which changes the phase that the next one sees.
    int64_t correction_ = 0;
};

}  // namespace ou
