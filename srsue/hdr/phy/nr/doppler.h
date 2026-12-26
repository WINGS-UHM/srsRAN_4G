// SPDX-License-Identifier: AGPL-3.0-or-later

#ifndef SRSUE_NR_DOPPLER_H
#define SRSUE_NR_DOPPLER_H

#include "srsran/config.h"
#include "srsran/phy/common/timestamp.h"
#include <atomic>
#include <memory>
#include <string>
#include <vector>

namespace srsue {
namespace nr {

/// Phase rotation of a complete NR baseband waveform, referenced to the radio sample clock.
class doppler
{
public:
  struct args_t {
    std::string model       = "hst";
    double      fd_hz       = 750.0;
    double      period_s    = 7.2;
    double      init_time_s = 0;
    std::string csv_file;

    /// If supplied, leave the waveform unchanged until the first PDU session is established.
    std::shared_ptr<const std::atomic<bool> > session_ready;
  };

  /// Validate and load the profile before starting the radio threads.
  bool init(const args_t& args, double srate_hz, std::string& error);

  /// Use the first RX timestamp as the common time origin before dispatching any UL workers.
  void set_time_origin(const srsran_timestamp_t& timestamp) { time_origin = timestamp; }

  void apply(cf_t* samples, uint32_t count, const srsran_timestamp_t& timestamp);

private:
  enum class model_t { hst, constant, sinusoidal, csv };
  struct point_t {
    double time_s;
    double fd_hz;
    double cycles; ///< Integrated frequency at this knot.
  };

  bool   load_csv(const std::string& filename, double& max_slope, std::string& error);
  double cycles(double time_s) const;

  model_t              model          = model_t::hst;
  double               srate_hz       = 0;
  double               fd_hz          = 0;
  double               period_s       = 0;
  double               init_time_s    = 0;
  srsran_timestamp_t   time_origin    = {};
  double               hst_crossing_s = 0;
  uint32_t             block_size     = 0;
  std::vector<point_t> points;

  std::shared_ptr<const std::atomic<bool> > session_ready;
};

struct doppler_channels {
  std::shared_ptr<doppler> dl;
  std::shared_ptr<doppler> ul;
};

} // namespace nr
} // namespace srsue

#endif // SRSUE_NR_DOPPLER_H
