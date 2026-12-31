#pragma once

#include <cstdint>
#include <optional>
#include <vector>

namespace ou {

/// The discrete Fourier transform of a power of two of values, in place.
class FourierTransform {
public:
    explicit FourierTransform(int64_t count);

    int64_t count() const { return count_; }
    void forward(double *real, double *imaginary) const;
    /// Undoes `forward`, scale included.
    void inverse(double *real, double *imaginary) const;

private:
    int64_t count_;
    std::vector<double> cosines_, sines_;
};

/// The discrete Fourier transform of real values, of any number of them above 1.
class RealTransform {
public:
    /// Magnitudes of the bins from 0 to half the number of values.
    /// - Parameter work: any vectors, to use again.
    void magnitudes(const std::vector<double> &values, std::vector<double> &result, std::vector<double> (&work)[2]);

private:
    void prepare(int64_t count);
    int64_t count_ = 0;
    std::optional<FourierTransform> transform_;
    /// For what is not a power of two, by the method of Bluestein.
    std::vector<double> chirp_[2], kernel_[2];
};

}  // namespace ou
