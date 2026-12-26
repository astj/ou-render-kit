// Ported from OpenUtau's Classic/Hifisampler/HifiGrowl.cs and HifiDsp.cs, which are ported from hifisampler's
// util/growl.py (https://github.com/openhachimi/hifisampler), licensed under the Apache License 2.0; see LICENSE in this
// folder.
// Modified: translated from Python to C# for OpenUtau, and from C# to C++. Keeps the curve from 0 to 100.
#pragma once

#include <cstdint>
#include <vector>

namespace ou {

/// Whether a curve of growl, from 0 to 100 with a point every `step` samples, does anything to `count` samples.
bool isGrowling(const std::vector<float> &curve, double step, int64_t count);

/// Makes a voice rough: the pitch of what is above 400 Hz jumps up and down, 80 times a second.
/// - Parameters:
///   - audio: as many samples as `band` and `drift` have, which are only there to work with.
///   - curve: not empty.
void applyGrowl(float *audio, const std::vector<float> &curve, double step, std::vector<double> &band, std::vector<double> &drift);

}  // namespace ou
