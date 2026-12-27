// SPDX-License-Identifier: AGPL-3.0-or-later

#include "srsue/hdr/phy/nr/doppler.h"
#include "srsran/phy/channel/hst.h"
#include "srsran/phy/utils/vector.h"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <sstream>

namespace srsue {
namespace nr {

bool doppler::init(const args_t& args, double srate_hz_, std::string& error)
{
  block_size    = 0;
  srate_hz      = srate_hz_;
  fd_hz         = args.fd_hz;
  period_s      = args.period_s;
  init_time_s   = args.init_time_s;
  time_origin   = {};
  session_ready = args.session_ready;
  points.clear();

  if (!std::isnormal(srate_hz) || srate_hz <= 0 || !std::isfinite(init_time_s)) {
    error = "requires a positive sample rate and a finite init_time_s";
    return false;
  }
  if (args.model != "csv" && (!std::isfinite(fd_hz) || std::abs(fd_hz) >= srate_hz / 2)) {
    error = "fd_hz must be finite and below half the sample rate in magnitude";
    return false;
  }
  if (!std::isnormal(period_s) || period_s <= 0) {
    error = "period_s must be finite and positive";
    return false;
  }
  if (args.model != "csv" && !args.csv_file.empty()) {
    error = "csv_file requires model = csv";
    return false;
  }

  double max_slope = 0;
  if (args.model == "hst") {
    // Use the same track and antenna geometry as the LTE high-speed train model.
    srsran_channel_hst_t train = {};
    srsran_channel_hst_init(&train, fd_hz, period_s, init_time_s);
    hst_crossing_s = train.dmin_m * period_s / (2 * train.ds_m);
    max_slope      = std::abs(fd_hz) / hst_crossing_s;
    model          = model_t::hst;
  } else if (args.model == "constant") {
    model = model_t::constant;
  } else if (args.model == "sinusoidal") {
    max_slope = 2 * M_PI * std::abs(fd_hz) / period_s;
    model     = model_t::sinusoidal;
  } else if (args.model == "csv") {
    if (!load_csv(args.csv_file, max_slope, error)) {
      return false;
    }
    model = model_t::csv;
  } else {
    error = "model must be hst, constant, sinusoidal or csv";
    return false;
  }
  if (!std::isfinite(max_slope) || !std::isfinite(cycles(init_time_s))) {
    error = "Doppler profile exceeds the numeric range";
    return false;
  }

  // Linearly interpolate phase between exact endpoints. For a frequency slope bounded by S Hz/s,
  // the phase error over dt seconds is at most 2*pi*S*dt^2/8. Limit oscillator drift separately.
  constexpr double max_phase_error = 1e-6;
  block_size                       = 1024;
  if (max_slope > 0) {
    double span = srate_hz * std::sqrt(8 * max_phase_error / (2 * M_PI * max_slope));
    block_size  = static_cast<uint32_t>(std::max(1.0, std::min<double>(block_size, span)));
  }
  return true;
}

bool doppler::load_csv(const std::string& filename, double& max_slope, std::string& error)
{
  if (filename.empty()) {
    error = "model = csv requires csv_file";
    return false;
  }
  std::ifstream file(filename);
  if (!file) {
    error = "cannot open csv_file '" + filename + "'";
    return false;
  }
  std::string line;
  uint32_t    line_no     = 0;
  bool        have_header = false;
  while (std::getline(file, line)) {
    ++line_no;
    auto first = line.find_first_not_of(" \t\r");
    if (first == std::string::npos || line[first] == '#') {
      continue;
    }
    if (!have_header && points.empty() &&
        line.substr(first, line.find_last_not_of(" \t\r") - first + 1) == "time_s,fd_hz") {
      have_header = true;
      continue;
    }
    std::istringstream row(line);
    point_t            point = {};
    char               comma = 0;
    if (!(row >> point.time_s >> comma >> point.fd_hz) || comma != ',' || !(row >> std::ws).eof() ||
        !std::isfinite(point.time_s) || !std::isfinite(point.fd_hz) || std::abs(point.fd_hz) >= srate_hz / 2 ||
        (points.empty() ? point.time_s != 0 : point.time_s <= points.back().time_s)) {
      error = "invalid time_s,fd_hz at " + filename + ":" + std::to_string(line_no) +
              " (start at zero, increase time strictly and keep |fd_hz| below half the sample rate)";
      return false;
    }
    if (!points.empty()) {
      const point_t& prev = points.back();
      const double   dt   = point.time_s - prev.time_s;
      point.cycles        = prev.cycles + 0.5 * (point.fd_hz + prev.fd_hz) * dt;
      if (!std::isfinite(point.cycles)) {
        error = "phase overflow at " + filename + ":" + std::to_string(line_no);
        return false;
      }
      max_slope = std::max(max_slope, std::abs(point.fd_hz - prev.fd_hz) / dt);
    }
    points.push_back(point);
  }
  if (file.bad() || points.size() < 2) {
    error = "csv_file must contain at least two time_s,fd_hz points";
    return false;
  }
  return true;
}

// Integral of instantaneous Doppler in cycles. Elapsed radio time keeps the phase coherent across
// TDD gaps, unequal cyclic prefixes, split FR2 reads and worker changes.
double doppler::cycles(double time_s) const
{
  switch (model) {
    case model_t::constant:
      return fd_hz * time_s;
    case model_t::sinusoidal: {
      // f(t) = fd_hz * sin(2*pi*t/period_s).
      double s = std::sin(M_PI * std::remainder(time_s, period_s) / period_s);
      return fd_hz * period_s * s * s / M_PI;
    }
    case model_t::hst: {
      // Integral of the signed frequency shift in srsran_channel_hst_execute. Each half-trip
      // starts and ends at the same phase, with the return trip reversing direction.
      double t      = std::remainder(time_s, period_s);
      double centre = period_s / 4;
      double delta  = std::hypot(std::abs(t) - centre, hst_crossing_s) - std::hypot(centre, hst_crossing_s);
      return (t < 0 ? -fd_hz : fd_hz) * delta;
    }
    case model_t::csv: {
      auto next = std::upper_bound(
          points.begin(), points.end(), time_s, [](double t, const point_t& p) { return t < p.time_s; });
      if (next == points.begin()) {
        return time_s * points.front().fd_hz;
      }
      // Interpolate frequency linearly between knots and hold the last frequency afterwards.
      const point_t& prev  = *(next - 1);
      double         dt    = time_s - prev.time_s;
      double         slope = next == points.end() ? 0 : (next->fd_hz - prev.fd_hz) / (next->time_s - prev.time_s);
      return prev.cycles + dt * (prev.fd_hz + 0.5 * slope * dt);
    }
  }
  return 0;
}

void doppler::apply(cf_t* samples, uint32_t count, const srsran_timestamp_t& timestamp)
{
  if (!samples || !count || !block_size || (model != model_t::csv && fd_hz == 0)) {
    return;
  }

  // The RX thread and the ordered TX workers each own an independent profile. Start a deferred
  // trace on its first block after session establishment, without consuming it during access.
  if (session_ready) {
    if (!session_ready->load(std::memory_order_relaxed)) {
      return;
    }
    time_origin = timestamp;
    session_ready.reset();
  }

  // Subtract whole seconds first to retain sample precision on GPS-disciplined radios.
  const double elapsed =
      static_cast<double>(timestamp.full_secs - time_origin.full_secs) + (timestamp.frac_secs - time_origin.frac_secs);
  const double start = elapsed + init_time_s;
  double       phase = cycles(start);
  for (uint32_t offset = 0; offset < count;) {
    uint32_t n   = std::min(block_size, count - offset);
    double   end = cycles(start + (offset + n) / srate_hz);
    double   arg = 2 * M_PI * std::remainder(phase, 1.0);
    cf_t     rotation;
    __real__ rotation = std::cos(arg);
    __imag__ rotation = std::sin(arg);

    cf_t* block = samples + offset;
    srsran_vec_apply_cfo(block, (end - phase) / n, block, n);
    srsran_vec_sc_prod_ccc(block, rotation, block, n);
    offset += n;
    phase = end;
  }
}

} // namespace nr
} // namespace srsue
