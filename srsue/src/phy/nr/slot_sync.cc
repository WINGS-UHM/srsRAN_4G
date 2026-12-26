// SPDX-FileCopyrightText: Copyright (C) 2013-2026 Software Radio Systems Limited
// SPDX-License-Identifier: AGPL-3.0-or-later

#include "srsue/hdr/phy/nr/slot_sync.h"

namespace srsue {
namespace nr {

slot_sync::slot_sync(srslog::basic_logger& logger_, const doppler_channels& channels_) :
  logger(logger_), channels(channels_)
{
}

slot_sync::~slot_sync()
{
  srsran_ue_sync_nr_free(&ue_sync_nr);
}

static int slot_sync_recv_callback(void* ptr, cf_t** buffer, uint32_t nsamples, srsran_timestamp_t* ts)
{
  if (ptr == nullptr) {
    return SRSRAN_ERROR_INVALID_INPUTS;
  }
  slot_sync* sync = (slot_sync*)ptr;

  cf_t* buffer_ptr[SRSRAN_MAX_CHANNELS] = {};
  buffer_ptr[0]                         = buffer[0];

  srsran::rf_buffer_t rf_buffer(buffer_ptr, nsamples);

  return sync->recv_callback(rf_buffer, ts);
}

bool slot_sync::init(const args_t& args, stack_interface_phy_nr* stack_, srsran::radio_interface_phy* radio_)
{
  stack = stack_;
  radio = radio_;

  srsran_ue_sync_nr_args_t ue_sync_nr_args = {};
  ue_sync_nr_args.max_srate_hz             = args.max_srate_hz;
  ue_sync_nr_args.min_scs                  = args.ssb_min_scs;
  ue_sync_nr_args.nof_rx_channels          = args.nof_rx_channels;
  ue_sync_nr_args.disable_cfo              = args.disable_cfo;
  ue_sync_nr_args.pbch_dmrs_thr            = args.pbch_dmrs_thr;
  ue_sync_nr_args.cfo_alpha                = args.cfo_alpha;
  ue_sync_nr_args.recv_obj                 = this;
  ue_sync_nr_args.recv_callback            = slot_sync_recv_callback;

  if (srsran_ue_sync_nr_init(&ue_sync_nr, &ue_sync_nr_args) < SRSRAN_SUCCESS) {
    logger.error("Error initiating UE SYNC NR object");
    return false;
  }

  return true;
}

int slot_sync::set_sync_cfg(const srsran_ue_sync_nr_cfg_t& cfg)
{
  // Print the configuration, it is essential to make sure the UE synchronizes with the wight cell
  if (logger.info.enabled()) {
    std::array<char, 512> ssb_cfg_str = {};
    srsran_ssb_cfg_to_str(&cfg.ssb, ssb_cfg_str.data(), (uint32_t)ssb_cfg_str.size());
    logger.info("SYNC: Setting SSB configuration %s Tracking N_id=%d.", ssb_cfg_str.data(), cfg.N_id);
  }

  ssb_periodicity_ms = cfg.ssb.periodicity_ms;

  // Set the synchronization configuration
  if (srsran_ue_sync_nr_set_cfg(&ue_sync_nr, &cfg) < SRSRAN_SUCCESS) {
    logger.error("SYNC: failed to set cell configuration for N_id %d", cfg.N_id);
    return SRSRAN_ERROR;
  }

  return SRSRAN_SUCCESS;
}

int slot_sync::recv_callback(srsran::rf_buffer_t& data, srsran_timestamp_t* rx_time)
{
  // This function is designed for being called from the UE sync object which will pass a null rx_time in case
  // receive dummy samples. So, rf_timestamp points at dummy timestamp in case rx_time is not provided
  srsran::rf_timestamp_t  dummy_ts     = {};
  srsran::rf_timestamp_t& rf_timestamp = (rx_time == nullptr) ? dummy_ts : last_rx_time;

  // Receive
  if (not radio->rx_now(data, rf_timestamp)) {
    return SRSRAN_ERROR;
  }

  srsran_timestamp_t dummy_flat_ts = {};

  // Load flat timestamp
  if (rx_time == nullptr) {
    rx_time = &dummy_flat_ts;
  }
  *rx_time = rf_timestamp.get(0);

  // A radio may already be running when the UE starts. Both directions use the same
  // first sample so a trace also advances during the wait for the first UL grant.
  if (forced_rx_time_init) {
    if (channels.ul) {
      channels.ul->set_time_origin(*rx_time);
    }
    if (channels.dl) {
      channels.dl->set_time_origin(*rx_time);
    }
  }
  if (channels.dl) {
    channels.dl->apply(data.get(0), data.get_nof_samples(), *rx_time);
  }

  // Save RF timestamp for the stack
  stack_tti_ts_new = rf_timestamp.get(0);

  // MAC timers advance in milliseconds even when a subframe requires several RF reads.
  if (advance_stack) {
    run_stack_tti();
  }

  logger.debug("SYNC:  received %d samples from radio", data.get_nof_samples());

  return data.get_nof_samples();
}

bool slot_sync::run_sfn_sync(cf_t* buffer)
{
  cf_t*                       samples[] = {buffer};
  srsran_ue_sync_nr_outcome_t outcome   = {};
  if (srsran_ue_sync_nr_zerocopy(&ue_sync_nr, samples, &outcome) < SRSRAN_SUCCESS) {
    logger.error("SYNC: error in zerocopy");
    return false;
  }

  // If in sync, update the index of the next subframe
  if (outcome.in_sync) {
    sf_idx = outcome.sfn * SRSRAN_NOF_SF_X_FRAME + outcome.sf_idx;
  }

  // Return true if the PHY in-sync
  return outcome.in_sync;
}

bool slot_sync::run_camping(srsran::rf_buffer_t& buffer, srsran::rf_timestamp_t& timestamp, uint32_t offset)
{
  // Run UE SYNC process using an external baseband buffer
  srsran_ue_sync_nr_outcome_t outcome = {};
  ue_sync_nr.ssb.cfg.periodicity_ms   = ssb_periodicity_ms.load();
  advance_stack                       = offset == 0;
  int ret =
      srsran_ue_sync_nr_zerocopy_partial(&ue_sync_nr, buffer.to_cf_t(), offset, buffer.get_nof_samples(), &outcome);
  advance_stack = true;
  if (ret < SRSRAN_SUCCESS) {
    logger.error("SYNC: error in zerocopy");
    return false;
  }

  // If in sync, update the index of the next subframe
  if (outcome.in_sync) {
    sf_idx = outcome.sfn * SRSRAN_NOF_SF_X_FRAME + outcome.sf_idx;
  }

  // Set RF timestamp
  *timestamp.get_ptr(0) = outcome.timestamp;

  // Return true if the PHY in-sync
  return outcome.in_sync;
}

void slot_sync::run_stack_tti()
{ // check timestamp reset
  if (forced_rx_time_init || srsran_timestamp_iszero(&stack_tti_ts) ||
      srsran_timestamp_compare(&stack_tti_ts_new, &stack_tti_ts) < 0) {
    if (srsran_timestamp_compare(&stack_tti_ts_new, &stack_tti_ts) < 0) {
      logger.warning("SYNC:  radio time seems to be going backwards (rx_time=%f, tti_ts=%f)",
                     srsran_timestamp_real(&stack_tti_ts_new),
                     srsran_timestamp_real(&stack_tti_ts));
      // time-stamp will be set to rx time below and run_tti() will be called with MIN_TTI_JUMP
    }

    // init tti_ts with last rx time
    logger.debug("SYNC:  Setting initial TTI time to %f", srsran_timestamp_real(&stack_tti_ts_new));
    srsran_timestamp_copy(&stack_tti_ts, &stack_tti_ts_new);
    forced_rx_time_init = false;
  }

  // Advance stack in time
  if (srsran_timestamp_compare(&stack_tti_ts_new, &stack_tti_ts) >= 0) {
    srsran_timestamp_t temp = {};
    srsran_timestamp_copy(&temp, &stack_tti_ts_new);
    srsran_timestamp_sub(&temp, stack_tti_ts.full_secs, stack_tti_ts.frac_secs);
    int32_t tti_jump = static_cast<int32_t>(srsran_timestamp_uint64(&temp, 1e3));
    tti_jump         = SRSRAN_MAX(tti_jump, MIN_TTI_JUMP);
    if (tti_jump > MAX_TTI_JUMP) {
      logger.warning("SYNC:  TTI jump of %d limited to %d", tti_jump, int(MAX_TTI_JUMP));
      tti_jump = SRSRAN_MIN(tti_jump, MAX_TTI_JUMP);
    }

    // Run stack
    logger.debug("run_stack_tti: calling stack tti=%d, tti_jump=%d", sf_idx, tti_jump);
    stack->run_tti(sf_idx, tti_jump);
    logger.debug("run_stack_tti: stack called");
  }

  // update timestamp
  srsran_timestamp_copy(&stack_tti_ts, &stack_tti_ts_new);
}

uint32_t slot_sync::get_subframe_idx() const
{
  return sf_idx;
}

} // namespace nr
} // namespace srsue
