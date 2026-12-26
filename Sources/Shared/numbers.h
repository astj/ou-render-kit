#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

// Every step is rounded on its own, on any processor. The results depend on it.
#if defined(__clang__)
#pragma STDC FP_CONTRACT OFF
#endif

namespace ou {

constexpr double kPi = 3.14159265358979323846;
constexpr double kSampleRate = 44100;

/// Towards zero, for any value.
inline int64_t toInteger(double value) {
    constexpr double limit = 1e15;
    if (std::isnan(value)) return 0;
    return static_cast<int64_t>(std::min(limit, std::max(-limit, value)));
}

/// To the nearest one, and to the even one of two that are as near.
inline int64_t toNearest(double value) { return toInteger(std::nearbyint(value)); }

template <typename T>
T clamp(T value, T low, T high) {
    return std::min(std::max(value, low), high);
}

}  // namespace ou
