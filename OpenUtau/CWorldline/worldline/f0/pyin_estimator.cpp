#include "pyin_estimator.h"

#include <cmath>
#include <cstdlib>
#include <memory>
#include <vector>

#include "pyin.h"

namespace worldline {

void PyinEstimator::Estimate(const std::vector<double>& samples, int fs,
                             double frame_ms, std::vector<double>* f0,
                             std::vector<double>* time_axis) {
  int nhop = static_cast<int>(std::round(fs * frame_ms / 1000.0));
  // The first estimate is discarded, so at least two frames are needed.
  if (nhop <= 0 || samples.size() / nhop < 2) {
    f0->clear();
    time_axis->clear();
    return;
  }
  int f0_len = 0;
  pyin_config config = pyin_init(nhop);
  std::unique_ptr<double, decltype(&std::free)> raw_f0(
      pyin_analyze(config, const_cast<double*>(samples.data()), samples.size(),
                   fs, &f0_len),
      &std::free);
  *f0 = std::vector<double>(raw_f0.get() + 1, raw_f0.get() + f0_len);
  *time_axis = std::vector<double>(f0_len - 1);
  for (int i = 0; i < time_axis->size(); ++i) {
    time_axis->data()[i] = 1.0 * nhop * i / fs;
  }
}

}  // namespace worldline
