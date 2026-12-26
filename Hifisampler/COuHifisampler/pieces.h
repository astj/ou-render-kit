#pragma once

#include <cstdint>
#include <vector>

namespace ou {

/// What to give the vocoder at a time.
struct Piece {
    /// The frames of the note it gets, and those it is for. The others are context.
    int64_t from, to, begin, end;
    std::vector<float> f0;
};

/// Splits notes that are longer than `longest` frames.
std::vector<Piece> split(const std::vector<float> &f0, int64_t longest);

}  // namespace ou
