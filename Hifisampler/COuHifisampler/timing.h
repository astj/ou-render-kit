// Ported from OpenUtau's Classic/Hifisampler/HifiSampler.cs, which is ported from hifisampler's
// backend/resampler.py (https://github.com/openhachimi/hifisampler), licensed under the Apache License 2.0 (see ../LICENSE).
// Modified: translated from Python to C# for OpenUtau, from C# to Swift for autau, and from Swift to C++.
#pragma once

#include <cstdint>
#include <vector>

#include "ou_hifisampler.h"
#include "recording.h"

namespace ou {

/// Which part of the recording each frame of the vocoder takes: the consonant at the speed the velocity gives it, and the
/// vowel stretched to fill the length. With `loop`, the vowel goes on forwards and backwards instead. Times are in seconds.
class NoteTiming {
public:
    /// - Parameter sourceFrames: of the whole recording. At least two.
    NoteTiming(const OuHifisamplerNote &note, int64_t sourceFrames);

    /// Whether anything can be made of the note. Nothing else is there when not.
    OuHifisamplerStatus status = OU_HIFISAMPLER_OK;
    /// What the wavtool asked for.
    double length = 0;
    /// Where the note is in the audio of the vocoder.
    double newStart = 0, newEnd = 0;
    /// Where each frame for the vocoder comes from. That is in the recording, or with `loop` in what it is like with the vowel
    /// repeated. Never goes back.
    std::vector<double> times;

    struct Interval {
        /// Analysis frames of the recording.
        int64_t before, after;
        double fraction;
    };
    /// The analysis frames around a time, and how far it is on the way from one to the other. Extrapolates before the middle
    /// of the first frame.
    Interval interval(double time) const;

    /// How much of the length the wavtool keeps comes from voiced parts of the recording.
    /// - Parameter interval: seconds from one value of `f0` to the next.
    double voicedRatio(const PitchTrack &f0, double interval) const;

    /// A curve of the note, such as its pitch, for each frame of the recording. Frames that the note uses more than once take
    /// the mean, and those that it does not use the nearest values.
    /// - Parameters:
    ///   - points: from the start of the note, one every `interval` seconds.
    ///   - none: for a note without them.
    std::vector<double> sourceValues(const std::vector<double> &points, double none, double interval) const;

private:
    /// Of the recording, and of what `times` are in.
    int64_t sourceFrames_, frames_;
    /// What is repeated. No frames without `loop`.
    int64_t loopStart_ = 0, loopFrames_ = 0;

    /// Which frame of the recording one of the `frames_` is.
    int64_t sourceFrame(int64_t frame) const;
};

/// Reads between the values, of which there has to be one. The first and the last go on.
double interpolated(const std::vector<double> &values, double position);

/// A value per analysis frame, read between the middles of the frames.
double valueAt(const std::vector<double> &values, int64_t sample);

/// The pitch of a note, as a smooth curve through the points of its bend. In MIDI note numbers.
class NotePitch {
public:
    /// - Parameter start: where the bend starts, in seconds.
    NotePitch(const OuHifisamplerNote &note, double start);

    double at(double time) const;

    static double frequency(double tone);
    static std::vector<double> bent(const OuHifisamplerNote &note);

private:
    double start_, interval_;
    std::vector<double> values_;
    /// The slope at each of them, per interval. Empty for fewer than three.
    std::vector<double> slopes_;
};

}  // namespace ou
