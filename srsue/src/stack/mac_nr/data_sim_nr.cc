// SPDX-License-Identifier: AGPL-3.0-or-later

#include "srsue/hdr/stack/mac_nr/data_sim_nr.h"
#include "srsran/common/common.h"
#include "srsran/srsran.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <random>

namespace srsue {

// Use the same one-layer 64-QAM estimate for the initial BSR and the startup rate.
static uint32_t estimate_full_slot_tbs(uint32_t nof_prb)
{
  uint32_t re = nof_prb * (SRSRAN_NSYMB_PER_SLOT_NR * SRSRAN_NRE - 36); // 36 DM-RS REs per PRB.
  return srsran_ra_nr_tbs(re, 1.0, 948.0 / 1024, 6, 1);
}

bool data_sim_nr_args_t::set_mode(const std::string& name)
{
  if (name == "exclusive") {
    mode = mode_t::exclusive;
  } else if (name == "adaptive") {
    mode = mode_t::adaptive;
  } else if (name == "additive") {
    mode = mode_t::additive;
  } else {
    return false;
  }
  return true;
}

const char* data_sim_nr_args_t::mode_name() const
{
  switch (mode) {
    case mode_t::exclusive:
      return "exclusive";
    case mode_t::adaptive:
      return "adaptive";
    case mode_t::additive:
      return "additive";
  }
  return "invalid";
}

double data_sim_nr_args_t::estimate_mbps(const srsran_carrier_nr_t&       carrier,
                                         const srsran_duplex_config_nr_t& duplex) const
{
  if (percent == 0 || carrier.nof_prb == 0 || carrier.nof_prb > SRSRAN_MAX_PRB_NR ||
      carrier.scs > SRSRAN_NR_MAX_NUMEROLOGY) {
    return 0;
  }

  // Two radio frames cover both TDD patterns. Weight partial uplink slots by their symbol count.
  constexpr uint32_t duration_ms = 2 * SRSRAN_NOF_SF_X_FRAME;
  uint32_t           ul_symbols  = 0;
  for (uint32_t slot = 0; slot < duration_ms * SRSRAN_NSLOTS_PER_SF_NR(carrier.scs); ++slot) {
    ul_symbols += srsran_duplex_nr_ul_symbols(&duplex, carrier.scs, slot);
  }
  double full_slots = static_cast<double>(ul_symbols) / SRSRAN_NSYMB_PER_SLOT_NR;
  return full_slots * estimate_full_slot_tbs(carrier.nof_prb) * (percent / 100.0) / (duration_ms * 1000.0);
}

bool data_sim_nr::init(const data_sim_nr_args_t& args_)
{
  if (args_.percent > 100) {
    return false;
  }
  args = args_;
  reset();
  if (args.percent != 0) {
    // Generate once. Equal MAC PDUs can reuse the encoded code blocks in the HARQ buffer.
    std::mt19937 random(args.seed);
    payload.resize(SRSRAN_SLOT_MAX_NOF_BITS_NR / 8);
    for (auto& byte : payload) {
      byte = static_cast<uint8_t>(random());
    }
  }
  return true;
}

void data_sim_nr::reset()
{
  std::lock_guard<std::mutex> lock(mutex);
  lcid         = 0;
  credit       = 0;
  metrics      = {};
  next_metrics = {};
}

bool data_sim_nr::step(uint32_t                         tti,
                       uint32_t                         lcid_,
                       uint16_t                         rnti_,
                       const srsran_carrier_nr_t&       carrier,
                       const srsran_duplex_config_nr_t& duplex)
{
  if (args.percent == 0 || lcid_ == 0 || rnti_ == SRSRAN_INVALID_RNTI || carrier.nof_prb == 0 ||
      carrier.nof_prb > SRSRAN_MAX_PRB_NR || carrier.scs > SRSRAN_NR_MAX_NUMEROLOGY) {
    if (active()) {
      reset();
    }
    return false;
  }

  std::lock_guard<std::mutex> lock(mutex);

  const bool same_grid = lcid == lcid_ && rnti == rnti_ && nof_prb == carrier.nof_prb &&
                         slots_per_ms == SRSRAN_NSLOTS_PER_SF_NR(carrier.scs);
  const uint32_t expected_tti = TTI_ADD(window_start_tti, metrics.duration_ms);
  if (same_grid && tti == TTI_SUB(expected_tti, 1)) {
    // Do not count the last synchronized subframe more than once.
    return false;
  }
  // The stack already fills in ordinary TTI jumps. A remaining discontinuity
  // starts a new radio interval, including when the same cell is reacquired.
  if (!same_grid || tti != expected_tti) {
    nof_prb          = carrier.nof_prb;
    slots_per_ms     = SRSRAN_NSLOTS_PER_SF_NR(carrier.scs);
    rnti             = rnti_;
    credit           = 0;
    window_start_tti = tti;
    metrics          = {};
    next_metrics     = {};
    // Actual grants refine the conversion. The target itself is independent of MCS.
    bytes_per_prb_symbol = estimate_full_slot_tbs(nof_prb) / (8.0 * nof_prb * SRSRAN_NSYMB_PER_SLOT_NR);
    lcid                 = lcid_;
  }

  uint32_t available = 0;
  for (uint32_t i = 0; i < slots_per_ms; ++i) {
    uint32_t symbols = srsran_duplex_nr_ul_symbols(&duplex, carrier.scs, tti * slots_per_ms + i);
    available += symbols * nof_prb;
    metrics.ul_slots += symbols != 0;
  }
  ++metrics.duration_ms;
  metrics.available += available;
  // Bound demand when the scheduler is busy. Never accumulate an unbounded catch-up burst.
  double limit = 20.0 * slots_per_ms * nof_prb * SRSRAN_NSYMB_PER_SLOT_NR;
  credit       = std::min(limit, credit + available * args.percent / 100.0);
  return metrics.duration_ms >= report_period_ms;
}

uint32_t data_sim_nr::buffer_state(uint32_t channel, uint32_t real_bytes)
{
  if (channel == 0 || lcid != channel) {
    return real_bytes;
  }
  std::lock_guard<std::mutex> lock(mutex);
  if (lcid != channel) {
    return real_bytes;
  }
  // Level 31 of the short BSR represents more than 150000 bytes.
  uint32_t bytes =
      args.percent == 100 ? 150001U : static_cast<uint32_t>(std::ceil(std::max(0.0, credit) * bytes_per_prb_symbol));
  if (args.mode == data_sim_nr_args_t::mode_t::adaptive) {
    return std::max(real_bytes, bytes);
  }
  return real_bytes + std::min(bytes, UINT32_MAX - real_bytes);
}

bool data_sim_nr::discard_sdu(uint32_t channel)
{
  if (channel == 0 || lcid != channel || args.mode != data_sim_nr_args_t::mode_t::exclusive) {
    return false;
  }
  std::lock_guard<std::mutex> lock(mutex);
  if (lcid != channel) {
    return false;
  }
  ++metrics.dropped_sdus;
  return true;
}

void data_sim_nr::fill_padding(uint8_t* dest, uint32_t len) const
{
  if (len > 0 && len <= payload.size()) {
    std::memcpy(dest, payload.data(), len);
  }
}

data_sim_nr::metrics_t* data_sim_nr::metrics_for_slot(uint32_t slot)
{
  // PHY workers prepare PUSCH several slots ahead of the stack clock. Count a grant
  // in its scheduled subframe, even across the SFN wrap or a reporting boundary.
  if (!active()) {
    return nullptr;
  }
  uint32_t elapsed = TTI_SUB(slot / slots_per_ms, window_start_tti);
  if (elapsed < report_period_ms) {
    return &metrics;
  }
  return elapsed < 2 * report_period_ms ? &next_metrics : nullptr;
}

void data_sim_nr::grant(uint32_t slot,
                        uint32_t prbs,
                        uint32_t symbols,
                        uint32_t tbs,
                        uint32_t rlc_bytes,
                        uint32_t padding_bytes,
                        bool     retx)
{
  if (!active() || prbs == 0 || symbols == 0 || tbs == 0) {
    return;
  }
  std::lock_guard<std::mutex> lock(mutex);
  metrics_t*                  m = metrics_for_slot(slot);
  if (m == nullptr) {
    return;
  }
  uint32_t used   = prbs * symbols;
  double   charge = used;
  double   limit  = 10.0 * slots_per_ms * nof_prb * SRSRAN_NSYMB_PER_SLOT_NR;
  if (rlc_bytes != 0) {
    double padding = static_cast<double>(used) * padding_bytes / tbs;
    if (args.mode == data_sim_nr_args_t::mode_t::additive) {
      charge = padding;
    } else if (args.mode == data_sim_nr_args_t::mode_t::adaptive) {
      // A burst of real SDUs can cover at most one full frame of future baseline demand.
      // Always debit the padding share so small targets still account for grant rounding.
      charge = std::min(charge, std::max(padding, credit + limit * args.percent / 100.0));
    }
  }
  credit = std::max(-limit, credit - charge);

  ++m->pusch_slots;
  m->granted += used;
  m->prbs += prbs;
  if (retx) {
    ++m->retx;
    return;
  }
  m->rlc_bytes += rlc_bytes;
  m->padding_bytes += padding_bytes;
  bytes_per_prb_symbol += (static_cast<double>(tbs) / used - bytes_per_prb_symbol) / 8.0;
}

void data_sim_nr::encoded(uint32_t slot, uint64_t duration_ns, bool cacheable, bool hit)
{
  std::lock_guard<std::mutex> lock(mutex);
  metrics_t*                  m = metrics_for_slot(slot);
  if (m != nullptr) {
    ++m->encoded;
    m->encode_ns += duration_ns;
    m->cache_hits += cacheable && hit;
    m->cache_misses += cacheable && !hit;
  }
}

data_sim_nr::metrics_t data_sim_nr::take_metrics()
{
  std::lock_guard<std::mutex> lock(mutex);
  metrics_t                   result = metrics;
  window_start_tti                   = TTI_ADD(window_start_tti, metrics.duration_ms);
  metrics                            = next_metrics;
  next_metrics                       = {};
  return result;
}

} // namespace srsue
