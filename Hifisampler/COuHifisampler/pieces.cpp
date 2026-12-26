#include "pieces.h"

#include "numbers.h"
#include "recording.h"

namespace ou {
namespace {

/// Frames that a piece has besides its own, on both sides.
constexpr int64_t kContext = 16;

/// How many periods the sine that the vocoder makes the waveform from goes through in a frame, on the way from one pitch to
/// the next.
double periods(float f0, float next) {
    // It has 64 samples in a frame.
    const double samples = 64;
    const double rate = kSampleRate / static_cast<double>(kHop) * samples;
    return (static_cast<double>(f0) * samples + static_cast<double>(next - f0) * (samples - 1) / 2) / rate;
}

}  // namespace

std::vector<Piece> split(const std::vector<float> &f0, int64_t longest) {
    const auto count = static_cast<int64_t>(f0.size());
    if (count == 0) return {};
    if (count <= longest) return {{0, count, 0, count, f0}};

    // The sine starts anew in each piece. These are the periods it has gone through before each frame.
    std::vector<double> phases(count);
    for (int64_t i = 1; i < count; i++) phases[i] = phases[i - 1] + periods(f0[i - 1], f0[i]);
    const int64_t step = longest - 2 * kContext;
    std::vector<Piece> pieces;
    for (int64_t begin = 0; begin < count;) {
        Piece piece;
        piece.from = std::max<int64_t>(0, begin - kContext);
        piece.to = std::min(count, begin + step + kContext);
        piece.begin = begin;
        piece.end = piece.to == count ? count : begin + step;
        piece.f0.assign(f0.begin() + piece.from, f0.begin() + piece.to);
        if (piece.from > 0) {
            // A slightly different pitch in the first half of the context gets the sine to where it has to be.
            const double missing = std::fmod(phases[piece.from], 1.0);
            // What `periods` adds up to for these frames, as far as it depends on them.
            double gone = 0;
            for (int64_t i = 0; i < kContext / 2; i++) gone += periods(piece.f0[i], piece.f0[i]);
            gone += periods(0, -piece.f0[0]);
            const auto factor = static_cast<float>(std::max(0.1, 1 + (missing > 0.5 ? missing - 1 : missing) / gone));
            for (int64_t i = 0; i < kContext / 2; i++) piece.f0[i] *= factor;
        }
        begin = piece.end;
        pieces.push_back(std::move(piece));
    }
    return pieces;
}

}  // namespace ou
