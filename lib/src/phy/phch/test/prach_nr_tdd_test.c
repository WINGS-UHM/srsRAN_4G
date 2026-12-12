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
#include "srsran/phy/phch/prach.h"
#include "srsran/phy/utils/vector.h"
#include <math.h>
#include <string.h>

// Check every FR1 unpaired configuration on the two initial access grids at 30.72 Msps.
static int test_tables(srsran_subcarrier_spacing_t scs)
{
  const uint32_t      slots_per_sf = SRSRAN_NSLOTS_PER_SF_NR(scs);
  srsran_carrier_nr_t carrier      = {};
  carrier.scs                      = scs;
  carrier.nof_prb                  = srsran_fr1_nof_prb(20, scs);
  carrier.fft_size                 = 2048 / slots_per_sf;

  srsran_duplex_config_nr_t duplex = {};
  duplex.mode                      = SRSRAN_DUPLEX_MODE_TDD;
  duplex.tdd.pattern1.period_ms    = 10;
  duplex.tdd.pattern1.nof_ul_slots = 10 * slots_per_sf;

  srsran_prach_cfg_t cfg = {};
  cfg.num_ra_preambles   = 64;
  cfg.freq_offset        = 2;
  cfg.zero_corr_zone     = 1;
  cfg.root_seq_idx       = 137;

  const uint32_t capacity = 4 * 30720;
  cf_t*          samples  = srsran_vec_cf_malloc(capacity + 1);
  TESTASSERT(samples != NULL);
  samples[capacity] = 42;
  for (cfg.config_idx = 0; cfg.config_idx < 256; ++cfg.config_idx) {
    const prach_nr_config_t* row = srsran_prach_nr_get_cfg_fr1_unpaired(cfg.config_idx);
    TESTASSERT(row != NULL && row->x != 0 && row->x <= 16 && row->y < row->x);
    TESTASSERT(row->nof_subframe_number > 0 && row->nof_subframe_number <= PRACH_NR_CFG_MAX_NOF_SF);
    bool     is_long = row->preamble_format <= SRSRAN_PRACH_NR_3;
    uint32_t count   = 0;
    for (uint32_t slot = 0; slot < row->x * 10 * slots_per_sf; ++slot) {
      uint32_t start = 0;
      if (!srsran_prach_nr_tdd_occasion(&duplex, scs, cfg.config_idx, slot, &start)) {
        continue;
      }
      TESTASSERT(start == row->starting_symbol);
      TESTASSERT(slot / (10 * slots_per_sf) == row->y);
      if (++count != 1) {
        continue;
      }
      // Include the alternate final waveform of combined A/B formats.
      uint32_t last   = is_long ? start : start + (row->nof_occasions - 1) * row->duration;
      int      length = srsran_prach_nr_tdd_gen(&carrier, &cfg, slot, last, 63, samples, capacity);
      TESTASSERT(length > 0 && length < capacity && samples[capacity] == 42);
      uint32_t symbol = is_long ? (last * slots_per_sf) % SRSRAN_NSYMB_PER_SLOT_NR : last;
      uint32_t offset = srsran_symbol_offset_nr(symbol, scs, carrier.fft_size);
      TESTASSERT(length > offset);
      TESTASSERT(offset == 0 || srsran_vec_avg_power_cf(samples, offset) == 0.0f);
      TESTASSERT(srsran_vec_avg_power_cf(samples + length, capacity - length) == 0.0f);
      TESTASSERT(fabsf(cabsf(samples[srsran_vec_max_abs_ci(samples, length)]) - 0.99f) < 1e-5f);
      TESTASSERT(srsran_prach_nr_tdd_gen(&carrier, &cfg, slot, last, 63, samples, length - 1) < 0);
      if (is_long) {
        static const uint32_t durations[] = {27744, 70176, 102992, 27744};
        TESTASSERT(length == offset + durations[row->preamble_format]);
      } else {
        TESTASSERT(length <= 30720 / slots_per_sf);
      }
    }
    uint32_t occasions = is_long ? 1 : SRSRAN_MIN(slots_per_sf, row->nof_prach_slots);
    TESTASSERT(count == occasions * row->nof_subframe_number && count != 0);
  }
  free(samples);
  return SRSRAN_SUCCESS;
}

static int test_tdd(void)
{
  srsran_duplex_config_nr_t duplex = {};
  duplex.mode                      = SRSRAN_DUPLEX_MODE_TDD;
  duplex.tdd.pattern1.period_ms    = 5;
  duplex.tdd.pattern1.nof_ul_slots = 1;
  uint32_t symbol                  = 0;
  // Format 0 occupies both slots of the subframe.
  TESTASSERT(!srsran_prach_nr_tdd_occasion(&duplex, srsran_subcarrier_spacing_30kHz, 7, 18, &symbol));
  duplex.tdd.pattern1.nof_ul_slots = 2;
  TESTASSERT(srsran_prach_nr_tdd_occasion(&duplex, srsran_subcarrier_spacing_30kHz, 7, 18, &symbol));
  TESTASSERT(symbol == 0);
  TESTASSERT(!srsran_prach_nr_tdd_occasion(&duplex, srsran_subcarrier_spacing_30kHz, 256, 18, &symbol));
  TESTASSERT(!srsran_prach_nr_tdd_occasion(&duplex, srsran_subcarrier_spacing_60kHz, 159, 19, &symbol));
  duplex.tdd.pattern1.nof_ul_slots   = 0;
  duplex.tdd.pattern1.nof_ul_symbols = 4;
  TESTASSERT(srsran_prach_nr_tdd_occasion(&duplex, srsran_subcarrier_spacing_30kHz, 79, 19, &symbol));
  TESTASSERT(symbol == 10);

  srsran_carrier_nr_t carrier = {};
  carrier.nof_prb             = 51;
  carrier.scs                 = srsran_subcarrier_spacing_30kHz;
  carrier.fft_size            = 1024;
  srsran_prach_cfg_t cfg      = {};
  cfg.num_ra_preambles        = 64;
  cfg.config_idx              = 79;
  cf_t samples[15360];
  TESTASSERT(srsran_prach_nr_tdd_gen(&carrier, &cfg, 19, symbol, 63, samples, 15360) > 0);
  cfg.root_seq_idx = 138;
  TESTASSERT(srsran_prach_nr_tdd_gen(&carrier, &cfg, 19, symbol, 0, samples, 15360) < 0);
  cfg.root_seq_idx = 0;
  cfg.freq_offset  = 40;
  TESTASSERT(srsran_prach_nr_tdd_gen(&carrier, &cfg, 19, symbol, 0, samples, 15360) < 0);
  return SRSRAN_SUCCESS;
}

int main(void)
{
  TESTASSERT(test_tables(srsran_subcarrier_spacing_15kHz) == SRSRAN_SUCCESS);
  TESTASSERT(test_tables(srsran_subcarrier_spacing_30kHz) == SRSRAN_SUCCESS);
  TESTASSERT(test_tdd() == SRSRAN_SUCCESS);
  return SRSRAN_SUCCESS;
}
