// SPDX-License-Identifier: AGPL-3.0-or-later

#include "srsue/hdr/phy/nr/channel.h"
#include "srsran/phy/utils/vector.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <random>
#include <sstream>

namespace srsue {
namespace nr {

static cf_t phasor(double phase)
{
  cf_t result;
  __real__ result = std::cos(phase);
  __imag__ result = std::sin(phase);
  return result;
}

// Complex Box-Muller noise. Independent radius and angle indices come from a single 32-bit
// draw per sample. Keep the generator state across calls, including partial FR2 slots.
struct channel::awgn {
  std::mt19937             rng;
  std::array<float, 65536> radius;
  std::array<cf_t, 4096>   angle;

  awgn(uint32_t seed, float rms) : rng(seed)
  {
    for (unsigned i = 0; i < radius.size(); ++i) {
      radius[i] = rms * std::sqrt(-std::log((i + 0.5) / radius.size()));
    }
    for (unsigned i = 0; i < angle.size(); ++i) {
      angle[i] = phasor(2 * M_PI * i / angle.size());
    }
  }

  void apply(cf_t* samples, uint32_t count)
  {
    for (uint32_t i = 0; i < count; ++i) {
      uint32_t word = rng();
      samples[i] += angle[word % angle.size()] * radius[word >> 16];
    }
  }
};

// Overlap-save convolution with fractional path delays. Interpolate two impulse responses on
// the radio sample clock so the fading process is independent of the size of each RF read.
struct channel::fading {
  static constexpr unsigned half_len = 16;
  struct tap_t {
    uint32_t                                         first = 0;
    std::array<float, 2 * half_len + 1>              coeff = {};
    std::array<double, SRSRAN_CHANNEL_FADING_NTERMS> phase = {};
    std::array<double, SRSRAN_CHANNEL_FADING_NTERMS> rate  = {};
  };

  double             srate_hz    = 0;
  srsran_timestamp_t origin      = {};
  int64_t            next_sample = 0;
  int64_t            interval    = 0;
  int64_t            epoch       = 0;
  uint32_t           size        = 0;
  srsran_dft_plan_t  fft         = {};
  srsran_dft_plan_t  ifft        = {};
  std::vector<tap_t> taps;
  std::vector<cf_t>  history, input, spectrum, product, output, first, last;

  ~fading()
  {
    srsran_dft_plan_free(&fft);
    srsran_dft_plan_free(&ifft);
  }

  bool init(const std::string& name, double fs, uint32_t seed, std::string& error);
  void response(std::vector<cf_t>& result, int64_t sample);
  void apply(cf_t* samples, uint32_t count, const srsran_timestamp_t& timestamp);
};

bool channel::fading::init(const std::string& name, double fs, uint32_t seed, std::string& error)
{
  srsran_channel_fading_model_t model = srsran_channel_fading_model_none;
  if (name.compare(0, 3, "epa") == 0) {
    model = srsran_channel_fading_model_epa;
  } else if (name.compare(0, 3, "eva") == 0) {
    model = srsran_channel_fading_model_eva;
  } else if (name.compare(0, 3, "etu") == 0) {
    model = srsran_channel_fading_model_etu;
  }

  if (model == srsran_channel_fading_model_none || name.size() <= 3) {
    error = "fading.model must be none or a profile with maximum Doppler in Hz (epa5, eva70, etu300)";
    return false;
  }
  std::istringstream suffix(name.substr(3));
  double             fd = 0;
  if (!(suffix >> std::noskipws >> fd) || !suffix.eof() || !std::isfinite(fd) || fd < 0 || fd >= fs / 2) {
    error = "fading.model requires a finite, nonnegative maximum Doppler below half the sample rate";
    return false;
  }

  srsran_channel_fading_profile_t profile = {};
  if (srsran_channel_fading_get_profile(model, &profile) != SRSRAN_SUCCESS) {
    error = "failed to load fading profile";
    return false;
  }
  srate_hz = fs;
  // Use at least 64 updates per cycle of the fastest scatterer. Zero Doppler is a static channel.
  if (fd > 0) {
    interval = std::max<int64_t>(1, std::floor(fs / std::max(1.0, 64 * fd)));
  }

  double total_power = 0;
  for (unsigned i = 0; i < profile.nof_taps; ++i) {
    total_power += srsran_convert_dB_to_power(profile.power_db[i]);
  }
  std::mt19937                           rng(seed);
  std::uniform_real_distribution<double> uniform(0.0, 1.0);
  taps.resize(profile.nof_taps);
  for (unsigned i = 0; i < taps.size(); ++i) {
    tap_t&       tap   = taps[i];
    const double delay = profile.delay_ns[i] * 1e-9 * fs;
    tap.first          = static_cast<uint32_t>(delay);
    // A windowed sinc gives each path its fractional delay plus the same short causal delay.
    double sum = 0;
    for (unsigned k = 0; k < tap.coeff.size(); ++k) {
      double x     = M_PI * (static_cast<double>(k) - half_len - (delay - tap.first));
      tap.coeff[k] = (x == 0 ? 1 : std::sin(x) / x) * (0.5 + 0.5 * std::cos(x / (half_len + 1)));
      sum += tap.coeff[k];
    }
    const double power = srsran_convert_dB_to_power(profile.power_db[i]) / total_power;
    for (float& c : tap.coeff) {
      c *= std::sqrt(power / tap.phase.size()) / sum;
    }
    // Independent, uniformly distributed arrival angles within each angular sector.
    for (unsigned j = 0; j < tap.phase.size(); ++j) {
      tap.phase[j] = 2 * M_PI * uniform(rng);
      tap.rate[j]  = 2 * M_PI * fd * std::cos(M_PI * (j + uniform(rng)) / tap.phase.size());
    }
  }

  history.resize(taps.back().first + 2 * half_len);
  size = 256;
  while (size < 2 * history.size() || size < fs / 30000) {
    size *= 2;
  }
  if (srsran_dft_plan_c_estimate(&fft, size, SRSRAN_DFT_FORWARD) != SRSRAN_SUCCESS ||
      srsran_dft_plan_c_estimate(&ifft, size, SRSRAN_DFT_BACKWARD) != SRSRAN_SUCCESS) {
    error = "failed to initialize fading FFT";
    return false;
  }
  input.resize(size);
  spectrum.resize(size);
  product.resize(size);
  output.resize(size);
  first.resize(size);
  response(first, 0);
  if (interval) {
    last.resize(size);
    response(last, interval);
  }
  return true;
}

void channel::fading::response(std::vector<cf_t>& result, int64_t sample)
{
  const double t = sample / srate_hz;
  srsran_vec_cf_zero(input.data(), size);
  for (const tap_t& tap : taps) {
    cf_t gain = 0;
    for (unsigned j = 0; j < tap.phase.size(); ++j) {
      gain += phasor(tap.phase[j] + t * tap.rate[j]);
    }
    gain /= static_cast<float>(size); // The inverse transform is unnormalized.
    for (unsigned j = 0; j < tap.coeff.size(); ++j) {
      input[tap.first + j] += gain * tap.coeff[j];
    }
  }
  srsran_dft_run_c(&fft, input.data(), result.data());
}

void channel::fading::apply(cf_t* samples, uint32_t count, const srsran_timestamp_t& timestamp)
{
  const double elapsed =
      static_cast<double>(timestamp.full_secs - origin.full_secs) + (timestamp.frac_secs - origin.frac_secs);
  int64_t        pos     = std::llround(elapsed * srate_hz);
  const uint32_t overlap = history.size();

  // A TDD gap has zero input. Only the last filter length can affect the next burst.
  // Discard the old delay line if the radio clock moves backwards.
  int64_t gap = pos - next_sample;
  if (gap < 0 || gap >= overlap) {
    srsran_vec_cf_zero(history.data(), overlap);
  } else if (gap > 0) {
    std::move(history.begin() + gap, history.end(), history.begin());
    std::fill(history.end() - gap, history.end(), 0);
  }

  while (count != 0) {
    uint32_t n = std::min(count, size - overlap);
    if (interval) {
      if (pos < epoch || pos >= epoch + interval) {
        // Reuse the upper response when crossing a single interval. Jump directly over idle periods.
        int64_t start = pos - (pos % interval + interval) % interval;
        if (start == epoch + interval) {
          first.swap(last);
        } else {
          response(first, start);
        }
        epoch = start;
        response(last, epoch + interval);
      }
      n = std::min<uint32_t>(n, epoch + interval - pos);
    }

    srsran_vec_cf_copy(input.data(), history.data(), overlap);
    srsran_vec_cf_copy(input.data() + overlap, samples, n);
    srsran_vec_cf_zero(input.data() + overlap + n, size - overlap - n);
    srsran_vec_cf_copy(history.data(), input.data() + n, overlap);
    srsran_dft_run_c(&fft, input.data(), spectrum.data());

    srsran_vec_prod_ccc(spectrum.data(), first.data(), product.data(), size);
    srsran_dft_run_c(&ifft, product.data(), output.data());
    if (interval) {
      srsran_vec_prod_ccc(spectrum.data(), last.data(), product.data(), size);
      srsran_dft_run_c(&ifft, product.data(), input.data());
      const float step = 1.0f / interval;
      for (uint32_t i = 0; i < n; ++i) {
        uint32_t k = overlap + i;
        samples[i] = output[k] + (input[k] - output[k]) * (step * (pos - epoch + i));
      }
    } else {
      srsran_vec_cf_copy(samples, output.data() + overlap, n);
    }
    samples += n;
    count -= n;
    pos += n;
  }
  next_sample = pos;
}

channel::channel()  = default;
channel::~channel() = default;

bool channel::init(const srsran::channel::args_t& args,
                   const doppler::args_t&         motion,
                   double                         srate_hz,
                   bool                           uplink,
                   std::string&                   error)
{
  shift.reset();
  noise.reset();
  multipath.reset();
  if (!args.enable) {
    return true;
  }
  // The largest NR grid uses an 8192-point FFT at 120 kHz.
  if (!std::isnormal(srate_hz) || srate_hz <= 0 || srate_hz > 8192 * 120e3) {
    error = "requires a valid NR sample rate";
    return false;
  }
  std::unique_ptr<doppler> rotation;
  if (args.hst_enable) {
    rotation = std::make_unique<doppler>();
    if (!rotation->init(motion, srate_hz, error)) {
      error = "hst " + error;
      return false;
    }
  }
  float rms = 0;
  if (args.awgn_enable) {
    rms = srsran_convert_dB_to_amplitude(args.awgn_signal_power_dBfs - args.awgn_snr_dB);
    if (!std::isnormal(rms) || !std::isnormal(rms * rms)) {
      error = "awgn requires finite signal_power and snr with representable noise power";
      return false;
    }
  }
  // Use repeatable but independent random streams for the two directions.
  if (args.fading_enable && args.fading_model != "none") {
    auto paths = std::make_unique<fading>();
    if (!paths->init(args.fading_model, srate_hz, uplink ? 0x1234 : 0, error)) {
      return false;
    }
    multipath = std::move(paths);
  }
  if (args.awgn_enable) {
    noise = std::make_unique<awgn>(uplink ? 1235 : 1234, rms);
  }
  shift = std::move(rotation);
  return true;
}

void channel::set_time_origin(const srsran_timestamp_t& timestamp)
{
  if (shift) {
    shift->set_time_origin(timestamp);
  }
  if (multipath) {
    multipath->origin = timestamp;
  }
}

void channel::apply(cf_t* samples, uint32_t count, const srsran_timestamp_t& timestamp)
{
  if (!samples || count == 0) {
    return;
  }
  // Follow the LTE channel order. The HST session gate only affects the Doppler rotation.
  if (shift) {
    shift->apply(samples, count, timestamp);
  }
  if (noise) {
    noise->apply(samples, count);
  }
  if (multipath) {
    multipath->apply(samples, count, timestamp);
  }
}

} // namespace nr
} // namespace srsue
