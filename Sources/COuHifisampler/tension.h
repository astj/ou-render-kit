// Ported from OpenUtau's Classic/Hifisampler/HifiRdTension.cs and HifiDsp.cs, which are in the place of what hifisampler
// (https://github.com/openhachimi/hifisampler) does, licensed under the Apache License 2.0; see LICENSE in this folder.
// Modified: translated from C# to Swift for autau, and from Swift to C++. Reads the level of a harmonic no
// further than one bin from the loudest one. Can work on a part of a recording.
#pragma once

#include <functional>
#include <vector>

#include "recording.h"

namespace ou {

/// Tension of a voice: the harmonics get the levels that another shape of the glottal source gives them.
/// - Parameters:
///   - harmonic: the harmonic part of a recording.
///   - f0: of the recording, for every `kTensionHop` samples.
///   - tension: from -100 to 100, at a position in the recording.
///   - target: the pitch that the note has at a position in the recording.
/// - Returns: as many samples as there are of the recording.
std::vector<float> applyTension(const Recording &harmonic, const PitchTrack &f0, const std::function<double(int64_t)> &tension,
                                const std::function<double(int64_t)> &target);

/// For what comes from outside. Notes go from 8 to 12544 Hz, and damaged files beyond that.
double usablePitch(double hz);

}  // namespace ou
