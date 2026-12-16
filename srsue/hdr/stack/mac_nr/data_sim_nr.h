// SPDX-License-Identifier: AGPL-3.0-or-later

#ifndef SRSUE_DATA_SIM_NR_H
#define SRSUE_DATA_SIM_NR_H

#include "srsran/phy/common/phy_common_nr.h"
#include <atomic>
#include <mutex>
#include <string>
#include <vector>

namespace srsue {

struct data_sim_nr_args_t {
  enum class mode_t { exclusive, adaptive, additive };
  uint32_t percent = 0;
  mode_t   mode    = mode_t::exclusive;
  uint32_t seed    = 42;

  bool        set_mode(const std::string& name);
  const char* mode_name() const;

  /// Estimate the offered UL-SCH rate on the configured grid before scheduling and retransmissions.
  double estimate_mbps(const srsran_carrier_nr_t& carrier, const srsran_duplex_config_nr_t& duplex) const;
};

/// Virtual uplink queue for a single NR data bearer. Only the scheduler grants airtime.
/// The stack adds credit on its 1 ms clock. PHY workers charge each actual PUSCH allocation.
class data_sim_nr
{
public:
  struct metrics_t {
    uint32_t duration_ms   = 0;
    uint32_t ul_slots      = 0;
    uint32_t pusch_slots   = 0;
    uint32_t available     = 0; // PRB-symbols
    uint32_t granted       = 0; // PRB-symbols, including retransmissions
    uint32_t prbs          = 0;
    uint32_t retx          = 0;
    uint64_t padding_bytes = 0;
    uint64_t rlc_bytes     = 0;
    uint64_t dropped_sdus  = 0;
    uint32_t cache_hits    = 0;
    uint32_t cache_misses  = 0;
    uint32_t encoded       = 0;
    uint64_t encode_ns     = 0;
  };

  bool init(const data_sim_nr_args_t& args_);
  void reset();
  bool active() const { return lcid.load() != 0; }

  /// Called once per subframe. LCID zero indicates that the data bearer is unavailable.
  /// Returns true when a full reporting interval is available.
  bool      step(uint32_t                         tti,
                 uint32_t                         lcid_,
                 uint16_t                         rnti_,
                 const srsran_carrier_nr_t&       carrier,
                 const srsran_duplex_config_nr_t& duplex);
  uint32_t  buffer_state(uint32_t channel, uint32_t real_bytes);
  bool      discard_sdu(uint32_t channel);
  void      fill_padding(uint8_t* dest, uint32_t len) const;
  void      grant(uint32_t slot,
                  uint32_t prbs,
                  uint32_t symbols,
                  uint32_t tbs,
                  uint32_t rlc_bytes,
                  uint32_t padding_bytes,
                  bool     retx);
  void      encoded(uint32_t slot, uint64_t duration_ns, bool cacheable, bool hit);
  metrics_t take_metrics();

private:
  static constexpr uint32_t report_period_ms = 1000;
  metrics_t*                metrics_for_slot(uint32_t slot);

  data_sim_nr_args_t    args;
  std::vector<uint8_t>  payload;
  std::atomic<uint32_t> lcid = {0};
  std::mutex            mutex;
  uint16_t              rnti                 = 0;
  uint32_t              nof_prb              = 0;
  uint32_t              slots_per_ms         = 0;
  double                credit               = 0; // PRB-symbols
  double                bytes_per_prb_symbol = 0;
  uint32_t              window_start_tti     = 0;
  metrics_t             metrics;
  metrics_t             next_metrics;
};

} // namespace srsue

#endif // SRSUE_DATA_SIM_NR_H
