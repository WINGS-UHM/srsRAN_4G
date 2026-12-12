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

static int test_occasion(void)
{
  srsran_duplex_config_nr_t duplex = {};
  duplex.mode                      = SRSRAN_DUPLEX_MODE_TDD;
  duplex.tdd.pattern1.period_ms    = 5;
  duplex.tdd.pattern1.nof_dl_slots = 6;
  duplex.tdd.pattern1.nof_ul_slots = 3;
  TESTASSERT(!srsran_prach_nr_b4_is_occasion(&duplex, srsran_subcarrier_spacing_30kHz, 18));
  TESTASSERT(srsran_prach_nr_b4_is_occasion(&duplex, srsran_subcarrier_spacing_30kHz, 19));
  TESTASSERT(srsran_prach_nr_b4_is_occasion(&duplex, srsran_subcarrier_spacing_30kHz, 20479));
  duplex.tdd.pattern1.nof_ul_slots   = 0;
  duplex.tdd.pattern1.nof_ul_symbols = 4;
  TESTASSERT(!srsran_prach_nr_b4_is_occasion(&duplex, srsran_subcarrier_spacing_30kHz, 19));
  return SRSRAN_SUCCESS;
}

static int test_waveform(uint32_t fft_size, uint32_t cp_length, uint32_t first_bin)
{
  const uint32_t      slot_samples = 15 * fft_size;
  srsran_carrier_nr_t carrier      = {};
  carrier.scs                      = srsran_subcarrier_spacing_30kHz;
  carrier.nof_prb                  = 51;
  carrier.fft_size                 = fft_size;

  srsran_prach_cfg_t cfg = {};
  cfg.root_seq_idx       = 1;
  cfg.zero_corr_zone     = 1;
  cfg.freq_offset        = 11;
  cfg.num_ra_preambles   = 64;

  cf_t samples[slot_samples];
  int  length = srsran_prach_nr_b4_gen(&carrier, &cfg, 19, 1, samples, slot_samples);
  TESTASSERT(length > 0 && (uint32_t)length == cp_length + 12 * fft_size);
  TESTASSERT(srsran_prach_nr_b4_gen(&carrier, &cfg, 19, 64, samples, slot_samples) < SRSRAN_SUCCESS);
  TESTASSERT(memcmp(samples, samples + fft_size, cp_length * sizeof(cf_t)) == 0);
  TESTASSERT(memcmp(samples + cp_length, samples + cp_length + 11 * fft_size, fft_size * sizeof(cf_t)) == 0);
  TESTASSERT(srsran_vec_avg_power_cf(samples + length, slot_samples - length) == 0.0f);

  // Demodulate one repetition and recover the short sequence from the occupied bins.
  cf_t              spectrum[fft_size];
  cf_t              sequence_bins[SRSRAN_PRACH_N_ZC_SHORT];
  cf_t              sequence[SRSRAN_PRACH_N_ZC_SHORT];
  srsran_dft_plan_t fft  = {};
  srsran_dft_plan_t ifft = {};
  TESTASSERT(srsran_dft_plan_c(&fft, fft_size, SRSRAN_DFT_FORWARD) == SRSRAN_SUCCESS);
  TESTASSERT(srsran_dft_plan_c(&ifft, SRSRAN_PRACH_N_ZC_SHORT, SRSRAN_DFT_BACKWARD) == SRSRAN_SUCCESS);
  srsran_dft_run_c(&fft, samples + cp_length, spectrum);
  for (uint32_t i = 0; i < SRSRAN_PRACH_N_ZC_SHORT; ++i) {
    sequence_bins[i] = spectrum[first_bin + i];
  }
  TESTASSERT(cabsf(spectrum[first_bin - 1]) < 1e-2f);
  TESTASSERT(cabsf(spectrum[first_bin + SRSRAN_PRACH_N_ZC_SHORT]) < 1e-2f);
  srsran_dft_run_c(&ifft, sequence_bins, sequence);

  // Root index 1 selects root 138. Preamble 1 has a cyclic shift of 2 when N_CS is 2.
  cf_t gain = sequence[0] / cexpf(-I * (float)(M_PI * 138 * 2 * 3 / 139.0));
  TESTASSERT(cabsf(gain) > 1.0f);
  for (uint32_t i = 0; i < SRSRAN_PRACH_N_ZC_SHORT; ++i) {
    uint32_t n   = (i + 2) % SRSRAN_PRACH_N_ZC_SHORT;
    cf_t     ref = cexp(-I * M_PI * 138 * n * (n + 1) / 139.0);
    TESTASSERT(cabsf(sequence[i] / gain - ref) < 1e-3f);
  }

  srsran_dft_plan_free(&ifft);
  srsran_dft_plan_free(&fft);
  return SRSRAN_SUCCESS;
}

int main(void)
{
  TESTASSERT(test_occasion() == SRSRAN_SUCCESS);
  // Check the 20 MHz carrier at 23.04 and 30.72 MS/s independently of USE_LTE_RATES.
  TESTASSERT(test_waveform(768, 363, 596) == SRSRAN_SUCCESS);
  TESTASSERT(test_waveform(1024, 484, 852) == SRSRAN_SUCCESS);
  return SRSRAN_SUCCESS;
}
