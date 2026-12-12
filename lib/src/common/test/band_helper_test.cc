// SPDX-FileCopyrightText: Copyright (C) 2013-2026 Software Radio Systems Limited
// SPDX-License-Identifier: AGPL-3.0-or-later

#include "srsran/common/band_helper.h"
#include "srsran/common/test_common.h"

int bands_test_nr()
{
  srsran::srsran_band_helper bands;

  TESTASSERT(bands.nr_arfcn_to_freq(632628) == 3489.42e6);
  TESTASSERT(bands.nr_arfcn_to_freq(633928) == 3508.92e6); // default refPointA
  TESTASSERT(bands.nr_arfcn_to_freq(634240) == 3513.6e6);  // default ARFCN with freq divisible by 11.52 MHz
  // n28 n67
  TESTASSERT(bands.nr_arfcn_to_freq(140600) == 703.0e6);
  TESTASSERT(bands.nr_arfcn_to_freq(145800) == 729.0e6);
  TESTASSERT(bands.nr_arfcn_to_freq(153600) == 768.0e6);
  TESTASSERT(bands.nr_arfcn_to_freq(157600) == 788.0e6);
  // n20
  TESTASSERT(bands.nr_arfcn_to_freq(158200) == 791.0e6);
  TESTASSERT(bands.nr_arfcn_to_freq(160200) == 801.0e6);
  TESTASSERT(bands.nr_arfcn_to_freq(162200) == 811.0e6);
  TESTASSERT(bands.nr_arfcn_to_freq(168400) == 842.0e6);
  // n32 n75
  TESTASSERT(bands.nr_arfcn_to_freq(290400) == 1452.0e6);
  TESTASSERT(bands.nr_arfcn_to_freq(294400) == 1472.0e6);

  // check actual freqs for FDD carrier (example values are for 52 PRB)
  TESTASSERT(bands.get_center_freq_from_abs_freq_point_a(52, 175364) == 881.5e6);
  TESTASSERT(bands.get_center_freq_from_abs_freq_point_a(52, 166364) == 836.5e6);
  // n1
  TESTASSERT(bands.nr_arfcn_to_freq(384000) == 1920.0e6);
  TESTASSERT(bands.nr_arfcn_to_freq(388030) == 1940.15e6);
  TESTASSERT(bands.nr_arfcn_to_freq(391830) == 1959.15e6);
  TESTASSERT(bands.nr_arfcn_to_freq(434000) == 2170.0e6);
  // n3
  TESTASSERT(bands.get_duplex_mode(3) == SRSRAN_DUPLEX_MODE_FDD);
  TESTASSERT(bands.nr_arfcn_to_freq(342000) == 1710.0e6);
  TESTASSERT(bands.nr_arfcn_to_freq(348000) == 1740.0e6);
  TESTASSERT(bands.nr_arfcn_to_freq(361000) == 1805.0e6);
  TESTASSERT_EQ(1842.5e6, bands.nr_arfcn_to_freq(368500));
  TESTASSERT(bands.nr_arfcn_to_freq(376000) == 1880.0e6);
  TESTASSERT(bands.get_abs_freq_point_a_arfcn(52, 368500) == 367564);
  TESTASSERT(bands.get_abs_freq_ssb_arfcn(3, srsran_subcarrier_spacing_15kHz, 367564) > 367924);
  TESTASSERT_EQ(368410, bands.get_abs_freq_ssb_arfcn(3, srsran_subcarrier_spacing_15kHz, 367564, 12));
  // n5
  TESTASSERT(bands.get_duplex_mode(5) == SRSRAN_DUPLEX_MODE_FDD);
  TESTASSERT(bands.nr_arfcn_to_freq(176300) == 881.5e6);
  TESTASSERT(bands.freq_to_nr_arfcn(881.5e6) == 176300);
  TESTASSERT(bands.get_ul_arfcn_from_dl_arfcn(176300) == 167300);
  TESTASSERT(bands.nr_arfcn_to_freq(167300) == 836.5e6);
  TESTASSERT(bands.get_abs_freq_point_a_arfcn(52, 176300) == 175364);
  TESTASSERT(bands.get_abs_freq_ssb_arfcn(5, srsran_subcarrier_spacing_15kHz, 175364) > 175724);
  // n7 n38
  TESTASSERT(bands.get_duplex_mode(7) == SRSRAN_DUPLEX_MODE_FDD);
  TESTASSERT(bands.nr_arfcn_to_freq(500000) == 2500.0e6);
  TESTASSERT(bands.nr_arfcn_to_freq(508000) == 2540.0e6);
  TESTASSERT(bands.nr_arfcn_to_freq(522000) == 2610.0e6);
  TESTASSERT(bands.nr_arfcn_to_freq(538000) == 2690.0e6);
  TESTASSERT(bands.get_abs_freq_point_a_arfcn(52, 529920) == 528984);
  TESTASSERT(bands.get_abs_freq_ssb_arfcn(7, srsran_subcarrier_spacing_15kHz, 528984) > 529344);

  // n78
  TESTASSERT(bands.get_duplex_mode(78) == SRSRAN_DUPLEX_MODE_TDD);
  TESTASSERT(bands.nr_arfcn_to_freq(634240) == 3513.6e6);
  TESTASSERT(bands.get_abs_freq_point_a_arfcn(52, 634240) == 633928);
  TESTASSERT(bands.get_abs_freq_ssb_arfcn(78, srsran_subcarrier_spacing_30kHz, 633928) > 634168);

  const uint32_t max_valid_nr_arfcn = 3279165;

  // Max ARFCN is 3279165 at almost 10 GHz
  TESTASSERT(bands.nr_arfcn_to_freq(max_valid_nr_arfcn) == 99.99996e9);

  // Invalid ARFCN
  TESTASSERT(bands.nr_arfcn_to_freq(max_valid_nr_arfcn + 1) == 0.0);

  std::vector<uint32_t> band_vector = bands.get_bands_nr(632628);
  TESTASSERT(band_vector.size() == 2);
  TESTASSERT(band_vector.at(0) == 77);
  TESTASSERT(band_vector.at(1) == 78);

  // Invalid configs
  // For 30 kHz, 620001 is not a valid ARFCN, only every 2nd
  band_vector = bands.get_bands_nr(620001, srsran::srsran_band_helper::KHZ_30);
  TESTASSERT(band_vector.empty());

  return SRSRAN_SUCCESS;
}

static int test_n257()
{
  using helper = srsran::srsran_band_helper;
  helper         bands;
  constexpr auto scs = srsran_subcarrier_spacing_120kHz;
  TESTASSERT(bands.get_duplex_mode(257) == SRSRAN_DUPLEX_MODE_TDD);
  TESTASSERT(bands.get_ssb_pattern(257, scs) == SRSRAN_SSB_PATTERN_D);
  TESTASSERT(bands.get_ssb_scs(257) == scs);
  TESTASSERT(bands.get_band_from_dl_freq_Hz(27999.84e6) == 257);
  TESTASSERT(bands.get_band_from_dl_arfcn(2079163) == 257);
  TESTASSERT(bands.get_ul_arfcn_from_dl_arfcn(2079163) == 2079163);
  TESTASSERT(bands.nr_arfcn_to_freq(2079163) == 27999.84e6);
  TESTASSERT(bands.freq_to_nr_arfcn(27999.84e6) == 2079163);
  TESTASSERT(bands.get_bands_nr(2079162, helper::KHZ_120).empty());
  for (uint32_t prb : {32U, 66U, 132U, 264U}) {
    const uint32_t point_a = 2079163 - prb * 12;
    TESTASSERT(bands.get_center_freq_from_abs_freq_point_a(prb, point_a, scs) == 27999.84e6);
    TESTASSERT(bands.get_center_freq_from_abs_freq_point_a(prb - 4, point_a, scs, 2) == 27999.84e6);
    TESTASSERT(bands.get_abs_freq_point_a_from_center_freq(prb, 27999.84e6, scs) == bands.nr_arfcn_to_freq(point_a));
  }
  for (uint32_t arfcn : {2054167U, 2079163U, 2104165U}) {
    auto matching = bands.get_bands_nr(arfcn, helper::KHZ_120);
    TESTASSERT(!matching.empty() && matching.front() == 257);
  }
  auto     raster = bands.get_sync_raster(257, scs);
  uint32_t count  = 0;
  for (; !raster.end(); raster.next()) {
    if (!raster.in_band()) {
      continue;
    }
    TESTASSERT(raster.get_gscn() == 22388 + count);
    TESTASSERT(raster.get_frequency() == 26531.04e6 + count * 17.28e6);
    ++count;
  }
  TESTASSERT(count == 171);

  // At 50 MHz the SSB spans RBs 6 to 25. Table 13-8 row 1 starts four RBs earlier.
  TESTASSERT(bands.get_abs_freq_ssb_arfcn(257, scs, 2078779, 4) == 2079163);
  srsran_coreset_t coreset = {};
  TESTASSERT(srsran_coreset0_ssb_offset(1, scs, scs) == 4);
  TESTASSERT(srsran_coreset0_ssb_offset(4, scs, scs) < 0);
  TESTASSERT(srsran_coreset_zero(1, 14399999, scs, scs, 0, &coreset) < 0);
  TESTASSERT(srsran_coreset_zero(1, 23040000, scs, scs, 1, &coreset) == SRSRAN_SUCCESS);
  TESTASSERT(coreset.offset_rb == 2 && coreset.duration == 2 && srsran_coreset_get_bw(&coreset) == 24);
  TESTASSERT(srsran_coreset_zero(1, 23040000, scs, scs, 2, &coreset) < 0);
  TESTASSERT(srsran_coreset_zero(1, 23040000, scs, scs, 4, &coreset) < 0);
  TESTASSERT(srsran_coreset_zero(1, 34560000, scs, scs, 3, &coreset) == SRSRAN_SUCCESS);
  TESTASSERT(coreset.offset_rb == 0 && srsran_coreset_get_bw(&coreset) == 48);
  return SRSRAN_SUCCESS;
}

int main(int argc, char** argv)
{
  TESTASSERT(bands_test_nr() == SRSRAN_SUCCESS);
  TESTASSERT(test_n257() == SRSRAN_SUCCESS);

  return SRSRAN_SUCCESS;
}