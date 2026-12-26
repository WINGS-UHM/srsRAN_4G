// SPDX-License-Identifier: AGPL-3.0-or-later

#ifndef SRSUE_NR_CHANNEL_H
#define SRSUE_NR_CHANNEL_H

#include "doppler.h"
#include "srsran/phy/channel/channel.h"

namespace srsue {
namespace nr {

/// One direction of a single-antenna NR SA link. Only enabled effects allocate state.
class channel
{
public:
  channel();
  ~channel();
  channel(const channel&)            = delete;
  channel& operator=(const channel&) = delete;

  bool init(const srsran::channel::args_t& args,
            const doppler::args_t&         motion,
            double                         srate_hz,
            bool                           uplink,
            std::string&                   error);

  /// The RX thread supplies the common origin before dispatching any TX workers.
  void set_time_origin(const srsran_timestamp_t& timestamp);
  void apply(cf_t* samples, uint32_t count, const srsran_timestamp_t& timestamp);
  bool has_fading() const { return multipath != nullptr; }
  bool affects_silence() const { return noise || multipath; }

private:
  struct awgn;
  struct fading;
  std::unique_ptr<doppler> shift;
  std::unique_ptr<awgn>    noise;
  std::unique_ptr<fading>  multipath;
};

struct channel_pair {
  std::shared_ptr<channel> dl;
  std::shared_ptr<channel> ul;
};

} // namespace nr
} // namespace srsue

#endif // SRSUE_NR_CHANNEL_H
