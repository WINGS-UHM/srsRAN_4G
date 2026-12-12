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
#include "srsran/phy/dft/ofdm.h"
#include "srsran/phy/utils/vector.h"
#include <complex.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

static int test_grid(srsran_subcarrier_spacing_t scs, uint32_t nfft, uint32_t prbs, float offset)
{
  // A single subcarrier gives a closed-form time-domain reference independent of the receiver.
  const double   center_hz = scs == srsran_subcarrier_spacing_120kHz ? 27999.84e6 : 3549.99e6;
  const uint32_t nre       = SRSRAN_NRE * prbs;
  const uint32_t slots     = 1U << scs;
  const uint32_t rate      = nfft * 15000U * slots;
  const uint32_t capacity  = 16 * nfft;
  cf_t*          grid      = srsran_vec_cf_malloc(nre * 14);
  cf_t*          recovered = srsran_vec_cf_malloc(nre * 14);
  cf_t*          samples   = srsran_vec_cf_malloc(capacity);
  TESTASSERT(grid && recovered && samples);

  srsran_ofdm_t     tx      = {};
  srsran_ofdm_t     rx      = {};
  srsran_ofdm_cfg_t cfg     = {};
  cfg.keep_dc               = true;
  cfg.nof_prb               = prbs;
  cfg.symbol_sz             = nfft;
  cfg.nr_scs                = scs;
  cfg.grid_offset           = offset;
  cfg.phase_compensation_hz = center_hz;
  cfg.in_buffer             = grid;
  cfg.out_buffer            = samples;
  TESTASSERT(srsran_ofdm_tx_init_cfg(&tx, &cfg) == SRSRAN_SUCCESS);
  cfg.in_buffer        = samples;
  cfg.out_buffer       = recovered;
  cfg.rx_window_offset = 0.5f;
  TESTASSERT(srsran_ofdm_rx_init_cfg(&rx, &cfg) == SRSRAN_SUCCESS);

  uint32_t elapsed = 0;
  for (uint32_t slot = 0; slot != slots; ++slot) {
    srsran_ofdm_set_nr_slot(&tx, slot);
    srsran_ofdm_set_nr_slot(&rx, slot);
    TESTASSERT(tx.sf_sz == rx.sf_sz);
    uint32_t k = slot % 2 == 0 ? 0 : nre - 1;
    srsran_vec_cf_zero(grid, 14 * nre);
    for (uint32_t l = 0; l < 14; ++l) {
      grid[l * nre + k] = 1.0f;
    }
    samples[tx.sf_sz] = 5.0f + I;
    srsran_ofdm_tx_sf(&tx);
    TESTASSERT(samples[tx.sf_sz] == 5.0f + I);
    uint32_t pos = 0;
    for (uint32_t l = 0; l < 14; ++l) {
      uint32_t symbol = 14 * slot + l;
      uint32_t cp     = 9 * nfft / 128;
      if (symbol == 0 || symbol == 7 * slots) {
        cp += rate / 1920000;
      }
      TESTASSERT(srsran_symbol_offset_nr(symbol, scs, nfft) == elapsed + pos);
      float sign = offset == truncf(offset) ? 1.0f : -1.0f;
      for (uint32_t i = 0; i < cp; ++i) {
        TESTASSERT(samples[pos + i] == sign * samples[pos + nfft + i]);
      }
      double bin   = (int32_t)k - (int32_t)nre / 2 + offset;
      double phase = -2.0 * M_PI * center_hz * (elapsed + pos + cp) / rate;
      for (uint32_t i = 0; i < nfft; i += 31) {
        cf_t reference = cexp(I * (phase + 2.0 * M_PI * bin * i / nfft));
        TESTASSERT(cabsf(samples[pos + cp + i] - reference) < 1e-4f);
      }
      pos += nfft + cp;
    }
    TESTASSERT(pos == tx.sf_sz);
    TESTASSERT(pos == srsran_slot_len_nr(slot, scs, nfft));
    elapsed += pos;
    srsran_ofdm_rx_sf(&rx);
    if (offset != truncf(offset)) {
      // The UE can process the same buffer for CSI and data.
      srsran_ofdm_rx_sf(&rx);
    }
    for (uint32_t i = 0; i < nre * 14; ++i) {
      TESTASSERT(cabsf(recovered[i] / (float)nfft - grid[i]) < 1e-4f);
    }
  }
  TESTASSERT(elapsed == rate / 1000U);
  srsran_ofdm_tx_free(&tx);
  srsran_ofdm_rx_free(&rx);
  free(grid);
  free(recovered);
  free(samples);
  return SRSRAN_SUCCESS;
}

static int test_fr1_bandwidths(void)
{
  // TS 38.101-1 Table 5.3.2-1. Check both directions, including the absent 15 kHz allocations above 50 MHz.
  const uint32_t widths[]   = {10, 15, 20, 25, 30, 40, 50, 60, 70, 80, 90, 100};
  const uint32_t prbs[][12] = {{52, 79, 106, 133, 160, 216, 270, 0, 0, 0, 0, 0},
                               {24, 38, 51, 65, 78, 106, 133, 162, 189, 217, 245, 273},
                               {11, 18, 24, 31, 38, 51, 65, 79, 93, 107, 121, 135}};
  for (uint32_t mu = 0; mu < 3; ++mu) {
    srsran_subcarrier_spacing_t scs = (srsran_subcarrier_spacing_t)mu;
    for (uint32_t i = 0; i < sizeof(widths) / sizeof(widths[0]); ++i) {
      uint32_t n = prbs[mu][i];
      TESTASSERT(srsran_fr1_nof_prb(widths[i], scs) == n);
      TESTASSERT(srsran_fr1_bandwidth_mhz(n, scs) == (n == 0 ? 0 : widths[i]));
      if (n == 0) {
        continue;
      }
      srsran_carrier_nr_t carrier = {};
      carrier.scs                 = scs;
      carrier.nof_prb             = n;
      uint32_t fft_size           = srsran_min_symbol_sz_rb(n);
      uint32_t rate               = fft_size * SRSRAN_SUBC_SPACING_NR(scs);
      TESTASSERT(srsran_carrier_nr_set_srate(&carrier, rate));
      TESTASSERT(carrier.fft_size == fft_size);
      TESTASSERT(!srsran_carrier_nr_set_srate(&carrier, rate / 2) && carrier.fft_size == fft_size);
      carrier.grid_offset = (fft_size - n * SRSRAN_NRE) / 2 + 1;
      TESTASSERT(srsran_carrier_nr_fft_size(&carrier) == 0);
    }
  }
  TESTASSERT(srsran_fr1_nof_prb(55, srsran_subcarrier_spacing_30kHz) == 0);
  TESTASSERT(srsran_fr1_nof_prb(100, srsran_subcarrier_spacing_120kHz) == 0);
  TESTASSERT(srsran_fr1_bandwidth_mhz(275, srsran_subcarrier_spacing_60kHz) == 0);
  return SRSRAN_SUCCESS;
}

static int test_fr2_bandwidths(void)
{
  const uint32_t                    widths[] = {50, 100, 200, 400};
  const uint32_t                    prbs[]   = {32, 66, 132, 264};
  const srsran_subcarrier_spacing_t scs      = srsran_subcarrier_spacing_120kHz;
  for (uint32_t i = 0; i < sizeof(widths) / sizeof(widths[0]); ++i) {
    TESTASSERT(srsran_fr2_nof_prb(widths[i], scs) == prbs[i]);
    TESTASSERT(srsran_fr2_bandwidth_mhz(prbs[i], scs) == widths[i]);
    TESTASSERT(srsran_min_symbol_sz_rb(prbs[i]) == (512U << i));
    // Check all eight slots, including the two different CP lengths and the phase at the carrier frequency.
    TESTASSERT(test_grid(scs, 512U << i, prbs[i], 0) == SRSRAN_SUCCESS);
  }
  TESTASSERT(srsran_fr2_nof_prb(50, srsran_subcarrier_spacing_60kHz) == 66);
  TESTASSERT(srsran_fr2_nof_prb(400, srsran_subcarrier_spacing_60kHz) == 0);
  TESTASSERT(srsran_fr2_bandwidth_mhz(0, srsran_subcarrier_spacing_60kHz) == 0);
  TESTASSERT(srsran_fr2_nof_prb(50, srsran_subcarrier_spacing_30kHz) == 0);
  TESTASSERT(srsran_fr2_nof_prb(20, scs) == 0);
  TESTASSERT(srsran_fr2_bandwidth_mhz(51, scs) == 0);
  return SRSRAN_SUCCESS;
}

int main(void)
{
  TESTASSERT(test_fr2_bandwidths() == SRSRAN_SUCCESS);
  TESTASSERT(test_fr1_bandwidths() == SRSRAN_SUCCESS);
  TESTASSERT(test_grid(srsran_subcarrier_spacing_15kHz, 1536, 106, 0) == SRSRAN_SUCCESS);
  TESTASSERT(test_grid(srsran_subcarrier_spacing_30kHz, 768, 51, 0) == SRSRAN_SUCCESS);
  TESTASSERT(test_grid(srsran_subcarrier_spacing_30kHz, 1024, 51, 0) == SRSRAN_SUCCESS);
  TESTASSERT(test_grid(srsran_subcarrier_spacing_30kHz, 4096, 273, 0) == SRSRAN_SUCCESS);
  TESTASSERT(test_grid(srsran_subcarrier_spacing_60kHz, 256, 18, -10.5f) == SRSRAN_SUCCESS);
  TESTASSERT(test_grid(srsran_subcarrier_spacing_60kHz, 512, 24, 28.5f) == SRSRAN_SUCCESS);
  TESTASSERT(test_grid(srsran_subcarrier_spacing_60kHz, 384, 24, -9) == SRSRAN_SUCCESS);
  TESTASSERT(test_grid(srsran_subcarrier_spacing_60kHz, 512, 24, 3) == SRSRAN_SUCCESS);
  TESTASSERT(test_grid(srsran_subcarrier_spacing_60kHz, 1024, 24, 174) == SRSRAN_SUCCESS);
  TESTASSERT(test_grid(srsran_subcarrier_spacing_60kHz, 1024, 24, -180) == SRSRAN_SUCCESS);
  TESTASSERT(test_grid(srsran_subcarrier_spacing_60kHz, 2048, 135, 0) == SRSRAN_SUCCESS);
  return SRSRAN_SUCCESS;
}
