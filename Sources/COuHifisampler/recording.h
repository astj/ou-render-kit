#pragma once

#include <cstdint>

namespace ou {

/// Samples per frame of the vocoder, of the analysis for it, and of tension.
constexpr int64_t kHop = 512, kOriginHop = 128, kTensionHop = 256;
constexpr int64_t kFftSize = 2048;
/// Of a mel frame.
constexpr int64_t kBands = 128;

/// All or a part of a recording. Positions count from the start of the recording.
struct Recording {
    const float *samples;
    int64_t count;
    int64_t start;
    /// Of the whole recording.
    int64_t length;

    /// Silence where there is nothing.
    float at(int64_t index) const { return index >= start && index < start + count ? samples[index - start] : 0; }
};

/// The pitch of a recording in Hz, 0 where unvoiced.
struct PitchTrack {
    const double *values;
    int64_t count;
    /// Which one of the whole recording is the first.
    int64_t start;

    double at(int64_t index) const { return index >= start && index < start + count ? values[index - start] : 0; }
};

/// Mirrors what is beyond the ends, without repeating these.
inline int64_t reflected(int64_t index, int64_t count) {
    if (index >= 0 && index < count) return index;
    if (count <= 1) return 0;
    const int64_t period = 2 * (count - 1);
    index = (index % period + period) % period;
    return index < count ? index : period - index;
}

}  // namespace ou
