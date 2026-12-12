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

#include "srsue/hdr/phy/nr/state.h"
#include "srsran/common/test_common.h"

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

  srsran_dci_ul_nr_t rar = {};
  rar.ctx.format         = srsran_dci_format_nr_rar;
  rar.ctx.ss_type        = srsran_search_space_type_rar;
  rar.ctx.rnti_type      = srsran_rnti_type_ra;
  rar.ctx.rnti           = 0x4601;
  rar.freq_domain_assigment = 110;

  state ue_state;
  srsran_slot_cfg_t rx_slot = {};
  rx_slot.idx               = 20477;
  ue_state.set_ul_pending_grant(cfg, rx_slot, rar);

  srsran_sch_cfg_nr_t pusch = {};
  uint32_t            pid   = 0;
  TESTASSERT(!ue_state.get_ul_pending_grant(3, pusch, pid));
  TESTASSERT(ue_state.get_ul_pending_grant(4, pusch, pid));
  TESTASSERT(pusch.grant.k == 7);
  TESTASSERT(pusch.grant.rnti == rar.ctx.rnti);
  TESTASSERT(pusch.grant.nof_prb == 3);
  TESTASSERT(!ue_state.get_ul_pending_grant(4, pusch, pid));
  return SRSRAN_SUCCESS;
}
