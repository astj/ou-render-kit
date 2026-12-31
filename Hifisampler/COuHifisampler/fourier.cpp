#include "fourier.h"

#include "numbers.h"

namespace ou {
namespace {

bool isPowerOfTwo(int64_t count) { return (count & (count - 1)) == 0; }

/// The least power of two that a transform of `count` values can be made with.
int64_t sizeFor(int64_t count) {
    if (isPowerOfTwo(count)) return count;
    int64_t size = 1;
    while (size < 2 * count - 1) size *= 2;
    return size;
}

/// Rounded to single precision, as torch has it.
double magnitude(double real, double imaginary) { return static_cast<float>(std::sqrt(real * real + imaginary * imaginary)); }

}  // namespace

FourierTransform::FourierTransform(int64_t count) : count_(count), cosines_(count - 1), sines_(count - 1) {
    for (int64_t k = 0; k < count / 2; k++) {
        const double angle = 2 * kPi * static_cast<double>(k) / static_cast<double>(count);
        cosines_[k] = std::cos(angle);
        sines_[k] = std::sin(angle);
    }
    // Store the last stage first. Each earlier stage takes a stride through it,
    // packed here so the butterfly loop reads consecutive coefficients.
    for (int64_t half = count / 4; half > 0; half /= 2) {
        const int64_t offset = count - 2 * half, step = count / (2 * half);
        for (int64_t k = 0; k < half; k++) {
            cosines_[offset + k] = cosines_[k * step];
            sines_[offset + k] = sines_[k * step];
        }
    }
}

void FourierTransform::forward(double *re, double *im) const {
    int64_t reversed = 0;
    for (int64_t i = 1; i < count_; i++) {
        int64_t bit = count_ >> 1;
        while (reversed & bit) {
            reversed ^= bit;
            bit >>= 1;
        }
        reversed |= bit;
        if (i < reversed) {
            std::swap(re[i], re[reversed]);
            std::swap(im[i], im[reversed]);
        }
    }
    for (int64_t half = 1; half < count_; half *= 2) {
        const int64_t offset = count_ - 2 * half;
        for (int64_t start = 0; start < count_; start += 2 * half) {
            for (int64_t k = 0; k < half; k++) {
                const double c = cosines_[offset + k], s = sines_[offset + k];
                const int64_t a = start + k, b = a + half;
                const double x = re[b] * c + im[b] * s, y = im[b] * c - re[b] * s;
                re[b] = re[a] - x;
                im[b] = im[a] - y;
                re[a] += x;
                im[a] += y;
            }
        }
    }
}

void FourierTransform::inverse(double *real, double *imaginary) const {
    // Swapping the parts turns the direction around.
    forward(imaginary, real);
    for (int64_t i = 0; i < count_; i++) {
        real[i] /= static_cast<double>(count_);
        imaginary[i] /= static_cast<double>(count_);
    }
}

void RealTransform::prepare(int64_t count) {
    // A changing gender can give each frame a different window but the same FFT size.
    const int64_t size = sizeFor(count);
    if (!transform_ || transform_->count() != size) transform_.emplace(size);
    count_ = count;
    if (isPowerOfTwo(count)) return;
    for (auto &part : chirp_) part.resize(count);
    // The gap between the mirrored ends may still contain the previous kernel.
    for (auto &part : kernel_) part.assign(size, 0);
    for (int64_t i = 0; i < count; i++) {
        // The square modulo 2n keeps the angle exact.
        const double angle = kPi * static_cast<double>(i * i % (2 * count)) / static_cast<double>(count);
        chirp_[0][i] = std::cos(angle);
        chirp_[1][i] = std::sin(angle);
        for (int part = 0; part < 2; part++) {
            kernel_[part][i] = chirp_[part][i];
            if (i > 0) kernel_[part][size - i] = chirp_[part][i];
        }
    }
    transform_->forward(kernel_[0].data(), kernel_[1].data());
}

void RealTransform::magnitudes(const std::vector<double> &values, std::vector<double> &result, std::vector<double> (&work)[2]) {
    if (static_cast<int64_t>(values.size()) != count_) prepare(static_cast<int64_t>(values.size()));
    const FourierTransform &transform = *transform_;
    std::vector<double> &real = work[0], &imaginary = work[1];
    real.assign(transform.count(), 0);
    imaginary.assign(transform.count(), 0);
    if (isPowerOfTwo(count_)) {
        std::copy(values.begin(), values.end(), real.begin());
        transform.forward(real.data(), imaginary.data());
    } else {
        for (int64_t i = 0; i < count_; i++) {
            real[i] = values[i] * chirp_[0][i];
            imaginary[i] = -values[i] * chirp_[1][i];
        }
        transform.forward(real.data(), imaginary.data());
        for (int64_t i = 0; i < transform.count(); i++) {
            const double re = real[i], im = imaginary[i];
            real[i] = re * kernel_[0][i] - im * kernel_[1][i];
            imaginary[i] = re * kernel_[1][i] + im * kernel_[0][i];
        }
        transform.inverse(real.data(), imaginary.data());
        // The chirp that is left to multiply with has a magnitude of 1.
    }
    result.resize(count_ / 2 + 1);
    for (size_t k = 0; k < result.size(); k++) result[k] = magnitude(real[k], imaginary[k]);
}

}  // namespace ou
