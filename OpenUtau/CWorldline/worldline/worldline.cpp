#include "worldline.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <memory>
#include <vector>

#include "world/cheaptrick.h"
#include "world/codec.h"
#include "world/d4c.h"
#include "world/dio.h"
#include "world/synthesis.h"
#include "worldline/common/vec_utils.h"
#include "worldline/f0/dio_estimator.h"
#include "worldline/f0/dio_ss_estimator.h"
#include "worldline/f0/f0_estimator.h"
#include "worldline/f0/harvest_estimator.h"
#include "worldline/f0/pyin_estimator.h"
#include "worldline/model/continuous_noise.h"
#include "worldline/model/effects.h"

static double** to2d(double* const arr, int length, int width) {
  double** arr2d = new double*[length];
  for (int i = 0; i < length; ++i) {
    arr2d[i] = arr + i * width;
  }
  return arr2d;
}

DLL_API int F0FrameCount(int length, int fs, double frame_period, int method) {
  if (length <= 0) {
    return 0;
  }
  // DIO, Harvest and the -1 placeholder all use the WORLD frame grid.
  int count = GetSamplesForDIO(fs, length, frame_period);
  if (method == 2) {
    // pyin steps by round(fs * frame_period / 1000) samples, which the rounding
    // can make slightly shorter than frame_period.
    int nhop =
        std::max(1, static_cast<int>(std::lround(fs * frame_period / 1000.0)));
    count = std::max(count, length / nhop);
  }
  return count;
}

DLL_API int F0(const float* samples, int length, int fs, double frame_period,
               int method, double* f0_out) {
  // Check if there's an issue with the WAV file
  if (length <= 0 || samples == nullptr || f0_out == nullptr) {
    return 0;
  }
  // Clamp to the count the caller sized its buffer with, so that a disagreement
  // between the two exports cannot write past the end of it.
  int capacity = F0FrameCount(length, fs, frame_period, method);
  // -1 asks for the frame count only: the caller fills the silent contour in.
  if (method == -1) {
    std::fill(f0_out, f0_out + capacity, 0);
    return capacity;
  }
  std::unique_ptr<worldline::F0Estimator> estimator;
  switch (method) {
    case 1:
      estimator = std::make_unique<worldline::HarvestEstimator>();
      break;
    case 2:
      estimator = std::make_unique<worldline::PyinEstimator>();
      break;
    default:
      estimator = std::make_unique<worldline::DioEstimator>();
      break;
  }
  std::vector<double> samples_vec(length, 0);
  std::copy(samples, samples + length, samples_vec.begin());
  std::vector<double> f0_vec;
  std::vector<double> ts_vec;
  estimator->Estimate(samples_vec, fs, frame_period, &f0_vec, &ts_vec);
  int f0_length = std::min(capacity, static_cast<int>(f0_vec.size()));
  std::copy(f0_vec.begin(), f0_vec.begin() + f0_length, f0_out);
  std::fill(f0_out + f0_length, f0_out + capacity, 0);
  return f0_length;
}

DLL_API void DecodeMgc(int f0_length, double* mgc, int mgc_size, int fft_size,
                       int fs, double* spectrogram) {
  int sp_size = fft_size / 2 + 1;
  double** mgc2d = to2d(mgc, f0_length, mgc_size);
  double** sp2d = to2d(spectrogram, f0_length, sp_size);
  DecodeSpectralEnvelope(mgc2d, f0_length, fs, fft_size, mgc_size, sp2d);
  delete[] sp2d;
}

DLL_API void DecodeBap(int f0_length, double* bap, int fft_size, int fs,
                       double* aperiodicity) {
  int bap_size = GetNumberOfAperiodicities(fs);
  int ap_size = fft_size / 2 + 1;
  double** bap2d = to2d(bap, f0_length, bap_size);
  double** ap2d = to2d(aperiodicity, f0_length, ap_size);
  DecodeAperiodicity(bap2d, f0_length, fs, fft_size, ap2d);
  delete[] ap2d;
}

void InitAnalysisConfig(AnalysisConfig* config, int fs, int hop_size,
                        int fft_size) {
  config->fs = fs;
  config->hop_size = hop_size;
  config->fft_size = fft_size;
  config->f0_floor = (float)GetF0FloorForCheapTrick(fs, fft_size);
  config->frame_ms = static_cast<double>(config->hop_size) * 1000.0 /
                     static_cast<double>(config->fs);
}

DLL_API void WorldAnalysisF0In(const AnalysisConfig* config, float* samples,
                               int num_samples, double* f0_in, int num_frames,
                               double* sp_env_out, double* ap_out) {
  std::vector<double> samples_vec;
  samples_vec.reserve(num_samples);
  std::copy(samples, samples + num_samples, std::back_inserter(samples_vec));
  std::vector<double> ts_vec;
  ts_vec.reserve(num_frames);
  for (int i = 0; i < num_frames; ++i) {
    ts_vec.push_back(i * config->frame_ms / 1000.0);
  }

  int sp_size = config->fft_size / 2 + 1;
  double** sp_env_2d = to2d(sp_env_out, num_frames, sp_size);
  double** ap_2d = to2d(ap_out, num_frames, sp_size);

  CheapTrickOption ct_option;
  InitializeCheapTrickOption(config->fs, &ct_option);
  ct_option.f0_floor = config->f0_floor;
  ct_option.fft_size = config->fft_size;
  CheapTrick(samples_vec.data(), samples_vec.size(), config->fs, ts_vec.data(),
             f0_in, num_frames, &ct_option, sp_env_2d);

  D4COption d4c_option;
  InitializeD4COption(&d4c_option);
  d4c_option.threshold = 0;
  D4C(samples_vec.data(), samples_vec.size(), config->fs, ts_vec.data(), f0_in,
      num_frames, config->fft_size, &d4c_option, ap_2d);

  delete[] sp_env_2d;
  delete[] ap_2d;
}

DLL_API int WorldSynthesisSampleCount(int f0_length, double frame_period,
                                      int fs) {
  if (f0_length <= 0) {
    return 0;
  }
  return 1 + static_cast<int>((f0_length - 1) * frame_period / 1000.0 * fs);
}

static void SynthesizeRows(const double* f0, int f0_length,
                           const double* const* sp, const double* const* ap,
                           int fft_size, double frame_period, int fs,
                           const double* tension, const double* breathiness,
                           const double* voicing, int y_length, double* y) {
  int sp_size = fft_size / 2 + 1;
  // WORLD only reads these rows. At zero tension the spline is zero
  // everywhere, so all neutral frames can share the same unit gains.
  std::vector<double> neutral(sp_size, 1.0);
  std::vector<double*> ten(f0_length, neutral.data());
  std::vector<std::vector<double>> curves;
  if (tension != nullptr) {
    curves.reserve(f0_length);
    for (int i = 0; i < f0_length; ++i) {
      const int value = std::lround((tension[i] - 0.5) * 200);
      if (value == 0) continue;
      curves.push_back(
          worldline::GetTensionCoefficients(f0[i], fs, value, sp_size));
      ten[i] = curves.back().data();
    }
  }

  std::vector<double> bre(f0_length, 1);
  if (breathiness != nullptr) {
    for (int i = 0; i < f0_length; ++i) {
      // Linear gain on the aperiodic part, continuous at 0.5 (= 1, unmodified):
      // [0, 0.5] -> [0, 1], (0.5, 1] -> (1, 3].
      bre[i] =
          breathiness[i] > 0.5 ? breathiness[i] * 4 - 1 : breathiness[i] * 2;
    }
  }

  std::vector<double> voi(f0_length, 1);
  if (voicing != nullptr) {
    for (int i = 0; i < f0_length; ++i) {
      voi[i] = voicing[i];
    }
  }

  Synthesis(f0, f0_length, sp, ap, fft_size, frame_period, fs,
            ten.data(), bre.data(), voi.data(), y_length, y);
}

DLL_API int WorldSynthesis(double* const f0, int f0_length,
                           double* const mgc_or_sp, bool is_mgc, int mgc_size,
                           double* const bap_or_ap, bool is_bap, int fft_size,
                           double frame_period, int fs, double* y,
                           double* const gender, double* const tension,
                           double* const breathiness, double* const voicing) {
  int bap_size = GetNumberOfAperiodicities(fs);
  int sp_size = fft_size / 2 + 1;

  double** sp = nullptr;
  if (is_mgc) {
    double** mgc2d = to2d(mgc_or_sp, f0_length, mgc_size);
    sp = new double*[f0_length];
    for (int i = 0; i < f0_length; ++i) {
      sp[i] = new double[sp_size];
    }
    DecodeSpectralEnvelope(mgc2d, f0_length, fs, fft_size, mgc_size, sp);
    delete[] mgc2d;
  } else {
    sp = to2d(mgc_or_sp, f0_length, sp_size);
  }

  double** ap = nullptr;
  if (is_bap) {
    double** bap2d = to2d(bap_or_ap, f0_length, bap_size);
    ap = new double*[f0_length];
    for (int i = 0; i < f0_length; ++i) {
      ap[i] = new double[sp_size];
    }
    DecodeAperiodicity(bap2d, f0_length, fs, fft_size, ap);
    delete[] bap2d;
  } else {
    ap = to2d(bap_or_ap, f0_length, sp_size);
  }

  int y_length = WorldSynthesisSampleCount(f0_length, frame_period, fs);

  if (gender != nullptr) {
    for (int i = 0; i < f0_length; ++i) {
      worldline::ShiftGender(sp[i], sp_size,
                             std::lround((gender[i] - 0.5) * 200));
    }
  }

  SynthesizeRows(f0, f0_length, sp, ap, fft_size, frame_period, fs,
                 tension, breathiness, voicing, y_length, y);

  if (is_mgc) {
    for (int i = 0; i < f0_length; ++i) {
      delete[] sp[i];
    }
  }
  delete[] sp;

  if (is_bap) {
    for (int i = 0; i < f0_length; ++i) {
      delete[] ap[i];
    }
  }
  delete[] ap;

  return y_length;
}

static void CheapTrickF0In(const AnalysisConfig* config,
                           std::vector<double>& samples,
                           const std::vector<double>& ts, double* f0_in,
                           int num_frames, double* sp_out) {
  int sp_size = config->fft_size / 2 + 1;
  double** sp_2d = to2d(sp_out, num_frames, sp_size);
  CheapTrickOption ct_option;
  InitializeCheapTrickOption(config->fs, &ct_option);
  ct_option.f0_floor = config->f0_floor;
  ct_option.fft_size = config->fft_size;
  CheapTrick(samples.data(), samples.size(), config->fs, ts.data(), f0_in,
             num_frames, &ct_option, sp_2d);
  delete[] sp_2d;
}

DLL_API void HnAnalysisF0In(const AnalysisConfig* config, const float* samples,
                            const float* harmonic, int num_samples,
                            double* f0_in, int num_frames, double* sp_env_out,
                            double* sp_harmonic_out, double* ap_out) {
  std::vector<double> x(samples, samples + num_samples);
  std::vector<double> h(harmonic, harmonic + num_samples);
  std::vector<double> n(num_samples);
  for (int i = 0; i < num_samples; ++i) {
    n[i] = x[i] - h[i];
  }
  std::vector<double> ts(num_frames);
  for (int i = 0; i < num_frames; ++i) {
    ts[i] = i * config->frame_ms / 1000.0;
  }
  CheapTrickF0In(config, x, ts, f0_in, num_frames, sp_env_out);
  CheapTrickF0In(config, h, ts, f0_in, num_frames, sp_harmonic_out);

  int fft_size = config->fft_size;
  int bins = fft_size / 2 + 1;
  int width = static_cast<int>(
      std::lround(400.0 / (static_cast<double>(config->fs) / fft_size)));
  auto ph = worldline::StftPower(h.data(), num_samples, config->hop_size,
                                 num_frames, fft_size);
  auto pn = worldline::StftPower(n.data(), num_samples, config->hop_size,
                                 num_frames, fft_size);
  worldline::SmoothFreq(ph, bins, width);
  worldline::SmoothFreq(pn, bins, width);
  for (int i = 0; i < num_frames; ++i) {
    bool unvoiced = f0_in[i] <= config->f0_floor;
    for (int k = 0; k < bins; ++k) {
      size_t j = static_cast<size_t>(i) * bins + k;
      double v = unvoiced ? 1 : pn[j] / (ph[j] + pn[j] + 1e-20);
      ap_out[j] = std::clamp(v, 1e-3, 1 - 1e-3);
    }
  }
}

DLL_API int WorldSynthesisContinuousNoise(
    double* const f0, int f0_length, double* const sp,
    double* const harmonic_sp, double* const ap, double* const stretch,
    int fft_size, int hop_size, int fs, uint64_t seed, double* y,
    double* const gender, double* const tension, double* const breathiness,
    double* const voicing) {
  if (f0_length <= 0) {
    return 0;
  }
  int sp_size = fft_size / 2 + 1;
  double frame_period = hop_size * 1000.0 / fs;
  int y_length = WorldSynthesisSampleCount(f0_length, frame_period, fs);

  // Both halves use the same rounded shift.
  std::vector<int> shifts(f0_length);
  size_t shifted_rows = 0;
  for (int i = 0; i < f0_length; ++i) {
    shifts[i] = std::lround((gender[i] - 0.5) * 200);
    if (shifts[i] != 0) ++shifted_rows;
  }

  // WORLD reads the rows. Share the fully periodic aperiodicity row and
  // copy only the harmonic spectra that ShiftGender needs to modify.
  std::vector<double> periodic(y_length);
  {
    std::vector<double> zero(sp_size, 0.0);
    std::vector<const double*> periodic_ap(f0_length, zero.data());
    std::vector<const double*> spectra(f0_length);
    // Reserve once so appending another shifted row cannot move earlier ones.
    std::vector<double> shifted;
    shifted.reserve(shifted_rows * sp_size);
    for (int i = 0; i < f0_length; ++i) {
      const double* row = harmonic_sp + static_cast<size_t>(i) * sp_size;
      if (shifts[i] != 0) {
        shifted.insert(shifted.end(), row, row + sp_size);
        double* copy = shifted.data() + (shifted.size() - sp_size);
        worldline::ShiftGender(copy, sp_size, shifts[i]);
        row = copy;
      }
      spectra[i] = row;
    }
    std::vector<double> no_breath(f0_length, 0.0);
    SynthesizeRows(f0, f0_length, spectra.data(), periodic_ap.data(), fft_size,
                   frame_period, fs, tension, no_breath.data(), voicing,
                   y_length, periodic.data());
  }

  // Noise half.
  double f0_floor = GetF0FloorForCheapTrick(fs, fft_size);
  double window_power = worldline::WindowPower(hop_size);
  auto target = [&](int i, double* row) {
    std::copy(sp + static_cast<size_t>(i) * sp_size,
              sp + static_cast<size_t>(i + 1) * sp_size, row);
    if (shifts[i] != 0) worldline::ShiftGender(row, sp_size, shifts[i]);
    // WorldSynthesis's breathiness gain on the aperiodic amplitude.
    double b = breathiness[i];
    double gain = b > 0.5 ? b * 4 - 1 : b * 2;
    // Below f0 CheapTrick's sp is flat at the first harmonic's level, not a
    // real spectrum. Use -60 dB here to avoid a hum, without copying all ap.
    int below = 0;
    if (f0[i] > f0_floor) {
      below =
          std::min(sp_size, static_cast<int>(std::ceil(f0[i] * fft_size / fs)));
    }
    const double* a = ap + static_cast<size_t>(i) * sp_size;
    for (int k = 0; k < sp_size; ++k) {
      row[k] *= (k < below ? 1e-3 : a[k]) * window_power * gain * gain;
    }
  };
  std::vector<double> alpha(f0_length);
  for (int i = 0; i < f0_length; ++i) {
    alpha[i] = std::clamp(2.0 - stretch[i], 0.0, 1.0);
  }
  auto noise =
      worldline::ContinuousNoise(target, f0_length, hop_size, y_length,
                                 alpha.data(), seed, fft_size);
  for (int i = 0; i < y_length; ++i) {
    y[i] = periodic[i] + noise[i];
  }
  return y_length;
}

// Emscripten requires a main() to link a cc_binary target
#ifdef __EMSCRIPTEN__
int main() { return 0; }
#endif
