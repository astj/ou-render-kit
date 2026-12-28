// Ported from OpenUtau (MIT, Copyright (c) 2014 StAkira): Analysis/GlottalRd.cs and Analysis/LfModel.cs. The latter is
// ported from ciglet (BSD-3-Clause, Copyright (c) 2016-2019, Kanru Hua); see ou_glottal.h.
#include "ou_glottal.h"

#include <array>

#include "numbers.h"

namespace ou {
namespace {

constexpr double kLowestRd = 0.02, kHighestRd = 3;
constexpr int kGrid = 64;
constexpr int64_t kMostHarmonics = 80;

// Those of std::complex look for special values first.
struct Complex {
    double re, im;
};
Complex operator+(Complex a, Complex b) { return {a.re + b.re, a.im + b.im}; }
Complex operator*(Complex a, Complex b) { return {a.re * b.re - a.im * b.im, a.re * b.im + a.im * b.re}; }
Complex operator/(Complex a, Complex b) {
    const double square = b.re * b.re + b.im * b.im;
    return {(a.re * b.re + a.im * b.im) / square, (a.im * b.re - a.re * b.im) / square};
}
Complex exponential(Complex z) {
    const double size = std::exp(z.re);
    return {size * std::cos(z.im), size * std::sin(z.im)};
}

/// Where a function is 0, by Brent.
template <typename Function>
double root(double from, double to, Function function) {
    const double precision = 1e-8;
    double a = from, b = to;
    double fa = function(a), fb = function(b);
    if (fa * fb >= 0) return (a + b) / 2;
    if (std::abs(fa) < std::abs(fb)) {
        std::swap(a, b);
        std::swap(fa, fb);
    }
    double c = a, fc = fa, d = 0;
    bool bisected = true;
    while (std::abs(fb) > precision && std::abs(a - b) > precision) {
        double s;
        if (fa != fc && fb != fc) {
            s = a * fb * fc / (fa - fb) / (fa - fc);
            s += b * fa * fc / (fb - fa) / (fb - fc);
            s += c * fa * fb / (fc - fa) / (fc - fb);
        } else {
            s = b - fb * (b - a) / (fb - fa);
        }
        const double last = bisected ? std::abs(b - c) : std::abs(c - d);
        bisected = s < (3 * a + b) / 4 || s > b || std::abs(s - b) >= last * 0.5 || last < precision;
        if (bisected) {
            s = (a + b) / 2;
            if (s == b || s == a) break;
        }
        const double fs = function(s);
        d = c;
        c = b;
        fc = fb;
        if (fa * fs < 0) {
            b = s;
            fb = fs;
        } else {
            a = s;
            fa = fs;
        }
        if (std::abs(fa) < std::abs(fb)) {
            std::swap(a, b);
            std::swap(fa, fb);
        }
    }
    return b;
}

/// Amplitudes of the harmonics in the glottal flow, relative to the first one.
std::vector<double> shape(double rd, double f0, int64_t count) {
    std::vector<double> result = glottalSpectrum(rd, f0, count);
    if (result.empty() || !(result[0] > 0)) return std::vector<double>(count, 1);
    const double first = result[0];
    for (int64_t k = 0; k < count; k++) result[k] = result[k] / static_cast<double>(k + 1) / first;
    return result;
}

/// What the lips do to a frequency.
double lipGain(double hz) {
    const double resistance = 128 / (9 * kPi * kPi);
    const double inductance = 8 * 0.015 / (3 * kPi * 340);
    const double reactance = 2 * kPi * hz * inductance;
    return reactance * resistance / std::sqrt(resistance * resistance + reactance * reactance);
}

double gridRd(double index) { return kLowestRd + (kHighestRd - kLowestRd) * index / (kGrid - 1); }

/// Power per harmonic for each Rd of the grid. The shape over harmonics is the same for all pitches below 800 Hz.
const std::array<std::vector<double>, kGrid> &gridPower() {
    static const auto power = [] {
        std::array<std::vector<double>, kGrid> result;
        for (int i = 0; i < kGrid; i++) {
            result[i] = shape(gridRd(i), 200, kMostHarmonics);
            for (double &value : result[i]) value *= value;
        }
        return result;
    }();
    return power;
}

}  // namespace

std::vector<double> glottalSpectrum(double rd, double f0, int64_t count) {
    const double rap = rd < 0.21 ? 1e-6 : (rd < 2.7 ? (-1 + 4.8 * rd) / 100 : 0.323 / rd);
    double rkp, rgp;
    if (rd < 2.7) {
        rkp = (22.4 + 11.8 * rd) / 100;
        rgp = 0.25 * rkp / ((0.11 * rd) / (0.5 + 1.2 * rkp) - rap);
    } else {
        const double upper = 1 - 1 / (2.17 * rd);
        rgp = 9.3552e-3 + 5.96 / (7.96 - 2 * upper);
        rkp = 2 * rgp * upper - 1.0428;
    }
    // Higher pitches are taken as this one, with its spectrum scaled.
    const double highest = 800, period = 1 / f0;
    const double scale = std::max(1.0, 1 / period / highest);
    const double t0 = std::max(period, 1 / highest);
    const double tp = t0 / (2 * rgp);
    const double te = tp * (rkp + 1), ta = t0 * rap;
    const double angular = kPi / tp;
    const double sine = std::sin(angular * te), cosine = std::cos(angular * te);

    const double e = root(1, 2 / (ta + 1e-9), [&](double x) { return 1 - std::exp((te - t0) * x) - ta * x; });
    const double decay = std::exp(e * (te - t0));
    const double area = (1 - decay) / (e * e * ta) + (te - t0) * decay / (e * ta);
    // By Newton.
    double a = 0;
    for (int i = 0; i < 8; i++) {
        const double value = sine * area * a * a + sine * a + angular * std::exp(-a * te) + angular * angular * sine * area - angular * cosine;
        a -= value / (2 * sine * area * a + sine - angular * te * std::exp(-a * te));
    }
    const double e0 = -1 / (std::exp(a * te) * sine);

    std::vector<double> result(count);
    for (int64_t k = 0; k < count; k++) {
        const double omega = 2 * kPi * (static_cast<double>(k + 1) * f0) / scale;
        const Complex s = {a, -omega};
        const Complex opening = Complex{e0, 0} / (s * s + Complex{angular * angular, 0}) *
                                (Complex{angular, 0} + exponential({a * te, -omega * te}) * Complex{a * sine - angular * cosine, -omega * sine});
        const double factor = e * (1 - e * ta);
        Complex rest = {0, -e * ta * omega};
        // It is not stable for small ones.
        if (factor >= 1) {
            const Complex turn = exponential({0, -omega * (t0 - te)});
            rest = rest + Complex{factor * (1 - turn.re), -factor * turn.im};
        }
        const Complex closing = exponential({0, -omega * te}) / (Complex{0, e * ta * omega} * Complex{e, omega}) * rest;
        const Complex sum = opening + closing;
        const double magnitude = std::hypot(sum.re, sum.im);
        result[k] = std::isnan(magnitude) ? 0 : magnitude;
    }
    return result;
}

double fitRd(const std::vector<double> &amplitudes, double f0) {
    const int64_t count = std::min(static_cast<int64_t>(amplitudes.size()), kMostHarmonics);
    if (count <= 1) return 1;
    std::vector<double> measured(count);
    for (int64_t k = 0; k < count; k++) {
        const double amplitude = amplitudes[k] / lipGain(static_cast<double>(k + 1) * f0);
        measured[k] = amplitude * amplitude + 1e-20;
    }
    // By Itakura and Saito.
    const auto &power = gridPower();
    std::array<double, kGrid> distances;
    for (int i = 0; i < kGrid; i++) {
        const std::vector<double> &model = power[i];
        const double gain = measured[0] / model[0];
        double sum = 0;
        for (int64_t k = 0; k < count; k++) {
            const double ratio = measured[k] / (model[k] * gain + 1e-30);
            sum += ratio - std::log(ratio) - 1;
        }
        distances[i] = sum / static_cast<double>(count);
    }
    const auto best = static_cast<int>(std::min_element(distances.begin(), distances.end()) - distances.begin());
    double index = best;
    if (best > 0 && best < kGrid - 1) {
        const double before = distances[best - 1], after = distances[best + 1];
        const double curvature = before - 2 * distances[best] + after;
        if (curvature > 0) index += clamp(0.5 * (before - after) / curvature, -0.5, 0.5);
    }
    return gridRd(index);
}

std::vector<double> smoothRd(const std::vector<std::optional<double>> &values, int64_t window) {
    const auto count = static_cast<int64_t>(values.size());
    std::vector<int64_t> known;
    for (int64_t i = 0; i < count; i++) {
        if (values[i]) known.push_back(i);
    }
    if (known.empty()) return std::vector<double>(count, 1);
    std::vector<double> filled(count);
    for (int64_t i = 0; i < count; i++) filled[i] = *values[i <= known.front() ? known.front() : known.back()];
    for (size_t n = 1; n < known.size(); n++) {
        const int64_t a = known[n - 1], b = known[n];
        for (int64_t i = a; i < b; i++) filled[i] = *values[a] + (*values[b] - *values[a]) * static_cast<double>(i - a) / static_cast<double>(b - a);
    }
    std::vector<double> result(count);
    for (int64_t i = 0; i < count; i++) {
        double sum = 0;
        for (int64_t j = i - window / 2; j < i - window / 2 + window; j++) sum += filled[clamp<int64_t>(j, 0, count - 1)];
        result[i] = sum / static_cast<double>(window);
    }
    return result;
}

std::vector<double> tensionGains(double rd, double tension, double f0) {
    const int64_t count = toInteger(kSampleRate / 2 / f0);
    const double tense = clamp(rd * std::pow(2.0, -tension / 100), kLowestRd, kHighestRd);
    const std::vector<double> before = shape(rd, f0, count);
    std::vector<double> gains = shape(tense, f0, count);
    for (int64_t k = 0; k < count; k++) gains[k] = std::log(std::max(before[k] > 0 ? gains[k] / before[k] : 1, 1e-9));
    return gains;
}

double gainAt(double harmonic, const std::vector<double> &tensionGains) {
    if (!(harmonic > 0) || tensionGains.empty()) return 1;
    if (!(harmonic < static_cast<double>(tensionGains.size() - 1))) return std::exp(tensionGains.back());
    const auto index = static_cast<int64_t>(harmonic);
    return std::exp(tensionGains[index] + (tensionGains[index + 1] - tensionGains[index]) * (harmonic - static_cast<double>(index)));
}

}  // namespace ou
