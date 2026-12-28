// Ported from OpenUtau (MIT, Copyright (c) 2014 StAkira): Analysis/GlottalRd.cs and Analysis/LfModel.cs. The latter is
// ported from ciglet (https://github.com/Sleepwalking/ciglet): cig_lfmodel_from_rd, lfparam_from_lfmodel,
// cig_lfmodel_spectrum and cig_fzero, translated to C#, then to Swift for autau, and then to C++.
//
// ciglet
// ===
//
// Copyright (c) 2016-2019, Kanru Hua
// All rights reserved.
//
// Redistribution and use in source and binary forms, with or without modification,
// are permitted provided that the following conditions are met:
//
// 1. Redistributions of source code must retain the above copyright notice, this
// list of conditions and the following disclaimer.
//
// 2. Redistributions in binary form must reproduce the above copyright notice,
// this list of conditions and the following disclaimer in the documentation and/or
// other materials provided with the distribution.
//
// 3. Neither the name of the copyright holder nor the names of its contributors
// may be used to endorse or promote products derived from this software without
// specific prior written permission.
//
// THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND
// ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
// WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
// DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE FOR
// ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
// (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
// LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON
// ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
// (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
// SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
#pragma once

#include <cstdint>
#include <optional>
#include <vector>

namespace ou {

/// The shape of the glottal source, described by the single parameter Rd: lower for a tense, bright voice.

/// The magnitudes that the model of Liljencrants and Fant gives harmonics 1 to `count` of a pitch in the derivative of the
/// glottal flow, with an excitation of 1.
std::vector<double> glottalSpectrum(double rd, double f0, int64_t count);

/// The highest harmonic that `fitRd` looks at, in Hz.
constexpr double kHighestFit = 8000;

/// The Rd that explains the amplitudes of the harmonics of `f0` best.
double fitRd(const std::vector<double> &amplitudes, double f0);

/// Fills the frames without a value from those around them, and takes averages of `window` frames.
std::vector<double> smoothRd(const std::vector<std::optional<double>> &values, int64_t window);

/// How much louder each harmonic of a pitch gets when the tension of a source changes, as logarithms. 100 halves its Rd.
std::vector<double> tensionGains(double rd, double tension, double f0);

/// The gain between the harmonics, which count from 0 here. The first one stays as it is.
double gainAt(double harmonic, const std::vector<double> &tensionGains);

}  // namespace ou
