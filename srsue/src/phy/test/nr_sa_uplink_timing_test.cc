/**
 * Copyright 2013-2023 Software Radio Systems Limited
 *
 * This file is part of srsRAN.
 *
 * srsRAN is free software: you can redistribute it and/or modify
 * it under the terms of the GNU Affero General Public License as
 * published by the Free Software Foundation, either version 3 of
 * the License, or (at your option) any later version.
 *
 * srsRAN is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU Affero General Public License for more details.
 *
 * A copy of the GNU Affero General Public License can be found in
 * the LICENSE file in the top-level directory of this distribution
 * and at http://www.gnu.org/licenses/.
 *
 */

#include "srsran/common/test_common.h"
#include "srsue/hdr/phy/nr/state.h"

int main()
{
  using namespace srsue::nr;
  TESTASSERT(tx_delay_slots(srsran_subcarrier_spacing_15kHz) == FDD_HARQ_DELAY_DL_MS);
  TESTASSERT(slot_add(srsran_subcarrier_spacing_15kHz, 10239, 4) == 3);
  TESTASSERT(slot_add(srsran_subcarrier_spacing_30kHz, 20479, tx_delay_slots(srsran_subcarrier_spacing_30kHz)) == 2);

  // At 30 kHz, a RAR's K2=4 plus the numerology-specific offset gives a seven-slot delay.
  srsran::phy_cfg_nr_t cfg;
  cfg.carrier.nof_prb              = 51;
  cfg.carrier.scs                  = srsran_subcarrier_spacing_30kHz;
  cfg.pusch.scs_cfg                = cfg.carrier.scs;
  cfg.pusch.nof_common_time_ra     = 1;
  cfg.pusch.common_time_ra[0].k    = 4;
  cfg.pusch.common_time_ra[0].sliv = 27;

  srsran_dci_ul_nr_t rar    = {};
  rar.ctx.format            = srsran_dci_format_nr_rar;
  rar.ctx.ss_type           = srsran_search_space_type_rar;
  rar.ctx.rnti_type         = srsran_rnti_type_ra;
  rar.ctx.rnti              = 0x4601;
  rar.freq_domain_assigment = 110;

  state             ue_state;
  srsran_slot_cfg_t rx_slot = {};
  rx_slot.idx               = 20477;
  ue_state.set_ul_pending_grant(cfg, rx_slot, rar);

  srsran_sch_cfg_nr_t pusch   = {};
  uint32_t            pid     = 0;
  uint32_t            sync_id = 0;
  TESTASSERT(!ue_state.get_ul_pending_grant(3, pusch, pid, sync_id));
  TESTASSERT(ue_state.get_ul_pending_grant(4, pusch, pid, sync_id));
  TESTASSERT(pusch.grant.k == 7 && sync_id == 0);
  TESTASSERT(pusch.grant.rnti == rar.ctx.rnti);
  TESTASSERT(pusch.grant.nof_prb == 3);
  TESTASSERT(!ue_state.get_ul_pending_grant(4, pusch, pid, sync_id));
  // A 60 kHz data BWP has four slots per millisecond. Grants and feedback wrap at SFN 1024.
  cfg.carrier.scs               = srsran_subcarrier_spacing_60kHz;
  cfg.carrier.nof_prb           = 24;
  cfg.pusch.scs_cfg             = cfg.carrier.scs;
  cfg.pusch.common_time_ra[0].k = 8;
  rx_slot.idx                   = 40957;
  srsran_dci_ul_nr_t grant      = {};
  grant.ctx.format              = srsran_dci_format_nr_0_0;
  grant.ctx.ss_type             = srsran_search_space_type_ue;
  grant.ctx.rnti_type           = srsran_rnti_type_c;
  grant.ctx.rnti                = 0x4601;
  grant.freq_domain_assigment   = 50;
  grant.pid                     = 7;
  ue_state.set_ul_pending_grant(cfg, rx_slot, grant);
  TESTASSERT(ue_state.get_ul_pending_grant(5, pusch, pid, sync_id));
  TESTASSERT(pid == 7 && pusch.grant.k == 8 && pusch.grant.nof_prb == 3);
  TESTASSERT(slot_add(cfg.carrier.scs, 40959, tx_delay_slots(cfg.carrier.scs)) == 4);
  TESTASSERT(4 * ta_step_sec(cfg.carrier.scs) == ta_step_sec(srsran_subcarrier_spacing_15kHz));
  srsran_harq_ack_resource_t resource = {};
  resource.k1                         = 8;
  srsran_pdsch_ack_nr_t ack           = {};
  ue_state.set_pending_ack(cfg.carrier.scs, rx_slot.idx, resource, true);
  TESTASSERT(!ue_state.get_pending_ack(4, ack));
  TESTASSERT(ue_state.get_pending_ack(5, ack) && ack.nof_cc == 1);
  ue_state.set_pending_ack(cfg.carrier.scs, rx_slot.idx, resource, true);
  ue_state.set_ul_pending_grant(cfg, rx_slot, grant);
  ue_state.clear_pending_grants();
  TESTASSERT(!ue_state.get_pending_ack(5, ack) && !ue_state.get_ul_pending_grant(5, pusch, pid, sync_id));
  // Clearing a pending grant on reconfiguration does not imply loss of sync.
  ue_state.set_ul_pending_grant(cfg, rx_slot, grant);
  TESTASSERT(ue_state.get_ul_pending_grant(5, pusch, pid, sync_id) && sync_id == 0);
  ue_state.set_pending_ack(cfg.carrier.scs, rx_slot.idx, resource, true);
  ue_state.set_ul_pending_grant(cfg, rx_slot, grant);
  ue_state.clear_pending_grants(true);
  TESTASSERT(!ue_state.get_pending_ack(5, ack) && !ue_state.get_ul_pending_grant(5, pusch, pid, sync_id));

  // Two K2 values separated by 20 slots must both survive. Skipped slots cannot leave stale grants or ACKs.
  cfg.pusch.common_time_ra[0].k = 28;
  grant.pid                     = 8;
  ue_state.set_ul_pending_grant(cfg, rx_slot, grant);
  cfg.pusch.common_time_ra[0].k = 8;
  grant.pid                     = 7;
  ue_state.set_ul_pending_grant(cfg, rx_slot, grant);
  TESTASSERT(!ue_state.get_ul_pending_grant(69, pusch, pid, sync_id));
  TESTASSERT(ue_state.get_ul_pending_grant(5, pusch, pid, sync_id) && pid == 7 && sync_id == 1);
  TESTASSERT(ue_state.get_ul_pending_grant(25, pusch, pid, sync_id) && pid == 8 && sync_id == 1);
  ue_state.set_pending_ack(cfg.carrier.scs, rx_slot.idx, resource, true);
  TESTASSERT(!ue_state.get_pending_ack(69, ack));
  ue_state.set_pending_ack(cfg.carrier.scs, 61, resource, true);
  TESTASSERT(ue_state.get_pending_ack(69, ack) && ack.cc[0].M == 1);
  // The shortest K1/K2 used by the 120 kHz cell is four slots. Both cross the SFN boundary here.
  cfg.carrier.scs               = srsran_subcarrier_spacing_120kHz;
  cfg.carrier.nof_prb           = 32;
  cfg.pusch.scs_cfg             = cfg.carrier.scs;
  cfg.pusch.common_time_ra[0].k = 4;
  rx_slot.idx                   = 81917;
  grant.freq_domain_assigment   = 66;
  ue_state.set_ul_pending_grant(cfg, rx_slot, grant);
  TESTASSERT(ue_state.get_ul_pending_grant(1, pusch, pid, sync_id));
  TESTASSERT(pusch.grant.nof_prb == 3 && pusch.grant.k == 4 && pid == 7);
  TESTASSERT(slot_add(cfg.carrier.scs, 81919, tx_delay_slots(cfg.carrier.scs)) == 2);
  TESTASSERT(8 * ta_step_sec(cfg.carrier.scs) == ta_step_sec(srsran_subcarrier_spacing_15kHz));
  resource.k1 = 4;
  ue_state.set_pending_ack(cfg.carrier.scs, rx_slot.idx, resource, true);
  TESTASSERT(!ue_state.get_pending_ack(0, ack) && ue_state.get_pending_ack(1, ack));
  return SRSRAN_SUCCESS;
}
