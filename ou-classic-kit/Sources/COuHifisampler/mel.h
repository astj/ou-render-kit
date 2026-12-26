// Ported from OpenUtau's Classic/Hifisampler/HifiMelSpectrogram.cs and HifiDsp.cs, which are ported from hifisampler's
// util/wav2mel.py (https://github.com/openhachimi/hifisampler), licensed under the Apache License 2.0; see LICENSE in this
// folder. That one is from SingingVocoders (https://github.com/openvpi/SingingVocoders, MIT), and its mel bands follow
// librosa (https://github.com/librosa/librosa, ISC); see THIRD_PARTY_NOTICES.md.
// Modified: translated from Python to C# for OpenUtau, from C# to Swift for autau, and from Swift to C++. Can read a part of
// a recording.
#pragma once

#include <cstdint>
#include <functional>
#include <vector>

#include "recording.h"

namespace ou {

std::vector<double> hann(int64_t count);

/// Mel spectrograms as the vocoder was trained on, `kBands` natural logarithms of magnitudes for each of the frames.
/// - Parameter keyShift: how far to move the formants of a frame of the recording, in semitones, by scaling its window.
std::vector<float> melSpectrogram(const Recording &recording, int64_t firstFrame, int64_t frames,
                                  const std::function<double(int64_t)> &keyShift);

}  // namespace ou
