// Ported from OpenUtau (MIT, Copyright (c) 2014 StAkira): Classic/SharpWavtool.cs, Format/Wave.cs
#include "ou_wavtool.h"

#include <vector>

#include "coalesce.h"
#include "numbers.h"
#include "phase.h"

struct OuWavtool {
    OuWavtoolKind kind;
    std::vector<float> output;
    ou::PhaseAlignment alignment;
    ou::Coalesce coalesce;
};

namespace {

/// An hour.
constexpr int64_t kLongest = 3600 * 44100;

bool isUsable(const OuWavtoolNote &note, const float *samples, int64_t count) {
    if (count < 0 || count > kLongest || note.offset < -kLongest || note.offset > kLongest) return false;
    if (!std::isfinite(note.frequencies[0]) || !std::isfinite(note.frequencies[1])) return false;
    for (const OuEnvelopePoint &point : note.envelope) {
        if (!std::isfinite(point.x) || !std::isfinite(point.y)) return false;
    }
    return std::all_of(samples, samples + count, [](float sample) { return std::isfinite(sample); });
}

/// Adds the note where it belongs. The phrase then ends with it, in any case.
void mix(const OuWavtoolNote &note, int64_t offset, const float *samples, int64_t count, std::vector<float> &output) {
    output.resize(std::max<int64_t>(0, offset + count));
    int next = 0;
    for (int64_t i = std::max<int64_t>(0, -offset); i < count; i++) {
        const auto x = static_cast<float>(i);
        while (next < 5 && x > note.envelope[next].x) next++;
        if (next == 5) break;
        if (next == 0) continue;
        const OuEnvelopePoint left = note.envelope[next - 1], right = note.envelope[next];
        output[offset + i] += samples[i] * (left.y + (right.y - left.y) * (x - left.x) / (right.x - left.x));
    }
}

/// Memory can run out. Where there are no exceptions, the program ends then.
template <typename Body>
bool attempt(Body body) {
#if defined(__cpp_exceptions)
    try {
        body();
    } catch (...) {
        return false;
    }
#else
    body();
#endif
    return true;
}

}  // namespace

void OuWavtoolFrequencyPositions(const OuWavtoolNote *note, int32_t count, int32_t positions[2]) {
    for (int side = 0; side < 2; side++) {
        const int64_t position = note->offset + ou::PhaseWindow(*note, side, count).middle;
        positions[side] = static_cast<int32_t>(ou::clamp<int64_t>(position, INT32_MIN, INT32_MAX));
    }
}

OuWavtool *OuWavtoolCreate(OuWavtoolKind kind) {
    if (kind != OU_WAVTOOL_CONVERGENCE && kind != OU_WAVTOOL_COALESCE && kind != OU_WAVTOOL_SIMPLE) return nullptr;
    OuWavtool *tool = nullptr;
    attempt([&] { tool = new OuWavtool{kind, {}, {}, {}}; });
    return tool;
}

int32_t OuWavtoolAdd(OuWavtool *tool, const OuWavtoolNote *note, const float *samples, int32_t count) {
    if (!isUsable(*note, samples, count)) return 0;
    return attempt([&] {
        if (tool->kind == OU_WAVTOOL_COALESCE) {
            tool->coalesce.add(*note, samples, count, tool->output);
            return;
        }
        int64_t offset = note->offset;
        if (tool->kind == OU_WAVTOOL_CONVERGENCE) offset += tool->alignment.shift(*note, samples, count);
        mix(*note, offset, samples, count, tool->output);
    });
}

int32_t OuWavtoolFinish(OuWavtool *tool) {
    if (tool->kind == OU_WAVTOOL_COALESCE) ou::Coalesce::softClip(tool->output);
    return static_cast<int32_t>(tool->output.size());
}

const float *OuWavtoolSamples(const OuWavtool *tool) { return tool->output.data(); }

void OuWavtoolFree(OuWavtool *tool) { delete tool; }

void OuQuantize(float *samples, int32_t count) {
    for (int32_t i = 0; i < count; i++) {
        const float sample = samples[i];
        samples[i] = std::isfinite(sample) ? std::trunc(ou::clamp(sample, -1.0f, 1.0f) * 32767) / 32768 : 0;
    }
}
