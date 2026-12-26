// SPDX-FileCopyrightText: Copyright (C) 2013-2026 Software Radio Systems Limited
// SPDX-License-Identifier: AGPL-3.0-or-later

#ifndef SRSUE_SLOT_SYNC_H
#define SRSUE_SLOT_SYNC_H

#include "doppler.h"
#include "srsran/interfaces/radio_interfaces.h"
#include "srsran/interfaces/ue_nr_interfaces.h"
#include "srsran/radio/rf_buffer.h"
#include "srsran/radio/rf_timestamp.h"
#include "srsran/srsran.h"
#include <atomic>

namespace srsue {
namespace nr {
class slot_sync
{
public:
  struct args_t {
    double                      max_srate_hz    = 1.92e6;
    uint32_t                    nof_rx_channels = 1;
    srsran_subcarrier_spacing_t ssb_min_scs     = srsran_subcarrier_spacing_15kHz;
    bool                        disable_cfo     = false;
    float                       pbch_dmrs_thr   = 0.0f; ///< PBCH DMRS correlation detection threshold (0 means auto)
    float                       cfo_alpha       = 0.0f; ///< CFO averaging alpha (0 means auto)
    int                         thread_priority = -1;
  };

  slot_sync(srslog::basic_logger& logger, std::shared_ptr<doppler> dl_doppler_ = nullptr);
  ~slot_sync();

  bool init(const args_t& args, stack_interface_phy_nr* stack_, srsran::radio_interface_phy* radio_);

  int set_sync_cfg(const srsran_ue_sync_nr_cfg_t& cfg);

  /// Update the SSB period from SIB1 without restarting SFN synchronization.
  void set_ssb_periodicity(uint32_t period_ms) { ssb_periodicity_ms = period_ms; }

  int  recv_callback(srsran::rf_buffer_t& rf_buffer, srsran_timestamp_t* timestamp);
  bool run_sfn_sync(cf_t* buffer);
  bool run_camping(srsran::rf_buffer_t& buffer, srsran::rf_timestamp_t& timestamp, uint32_t offset = 0);
  bool tracking() const { return ue_sync_nr.state == SRSRAN_UE_SYNC_NR_STATE_TRACK; }
  void run_stack_tti();

  uint32_t get_subframe_idx() const;

private:
  std::atomic<uint32_t>        ssb_periodicity_ms{0};
  const static int             MIN_TTI_JUMP = 1;    ///< Time gap reported to stack after receiving subframe
  const static int             MAX_TTI_JUMP = 1000; ///< Maximum time gap tolerance in RF stream metadata
  srslog::basic_logger&        logger;
  stack_interface_phy_nr*      stack = nullptr;
  srsran::radio_interface_phy* radio = nullptr;
  std::shared_ptr<doppler>     dl_doppler;
  srsran::rf_timestamp_t       last_rx_time;
  srsran_ue_sync_nr_t          ue_sync_nr          = {};
  srsran_timestamp_t           stack_tti_ts_new    = {};
  srsran_timestamp_t           stack_tti_ts        = {};
  bool                         advance_stack       = true;
  bool                         forced_rx_time_init = true; // Rx time sync after first receive from radio
  uint32_t                     sf_idx              = 0;
};
} // namespace nr
} // namespace srsue

#endif // SRSUE_SLOT_SYNC_H
