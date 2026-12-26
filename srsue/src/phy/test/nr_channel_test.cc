// SPDX-License-Identifier: AGPL-3.0-or-later

#include "srsran/common/test_common.h"
#include "srsran/phy/utils/vector.h"
#include "srsue/hdr/phy/nr/channel.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <limits>

extern "C" {
#include "srsran/phy/ch_estimation/dmrs_pdcch.h"
#include "srsran/phy/sync/ssb.h"
}

using namespace srsue::nr;

static float magnitude(cf_t sample)
{
  return std::hypot(__real__ sample, __imag__ sample);
}

static void test_awgn()
{
  srsran::channel::args_t args;
  args.awgn_enable            = true;
  args.awgn_signal_power_dBfs = -10;
  args.awgn_snr_dB            = 20;
  std::string error;
  channel     dl, ul;

  // The direction switch bypasses all effects, even if individual models are enabled.
  std::vector<cf_t> x(65536), y(x.size());
  TESTASSERT(dl.init(args, {}, 23.04e6, false, error));
  dl.apply(x.data(), x.size(), {});
  TESTASSERT(x == y);

  // Independent streams with a total complex noise power of -30 dBFS per direction.
  args.enable = true;
  TESTASSERT(dl.init(args, {}, 23.04e6, false, error));
  TESTASSERT(ul.init(args, {}, 23.04e6, true, error));
  dl.apply(x.data(), x.size(), {});
  ul.apply(y.data(), y.size(), {});
  for (const auto* samples : {&x, &y}) {
    float power = srsran_vec_avg_power_cf(samples->data(), samples->size());
    TESTASSERT(std::abs(power - 0.001f) < 0.00003f);
    TESTASSERT(magnitude(srsran_vec_acc_cc(samples->data(), samples->size())) / samples->size() < 0.0006f);
  }
  TESTASSERT(magnitude(srsran_vec_dot_prod_conj_ccc(x.data(), y.data(), x.size())) / x.size() < 0.00003f);

  // Restarting the generator on every read would repeat each block.
  std::vector<cf_t> repeated(x.size());
  TESTASSERT(dl.init(args, {}, 23.04e6, false, error));
  for (unsigned i = 0; i < x.size(); i += 8192) {
    dl.apply(repeated.data() + i, 8192, {0, i / 23.04e6});
  }
  TESTASSERT(x == repeated);

  args.awgn_snr_dB = std::numeric_limits<float>::infinity();
  TESTASSERT(!dl.init(args, {}, 23.04e6, false, error));
}

static void test_fading(double rate, const char* model, bool stationary)
{
  srsran::channel::args_t args;
  args.enable        = true;
  args.fading_enable = true;
  args.fading_model  = model;
  channel     contiguous, split;
  std::string error;
  TESTASSERT(contiguous.init(args, {}, rate, true, error));
  TESTASSERT(split.init(args, {}, rate, true, error));

  // Send an impulse just before a short TDD gap. The samples after it must include
  // the delayed paths, whether the intervening zeros were supplied or skipped.
  constexpr unsigned burst = 733;
  constexpr unsigned gap   = 8;
  std::vector<cf_t>  a(4097);
  a[burst - 1]  = 1.0f;
  a[burst + 23] = 1.0f;
  a.back()      = 1.0f;
  auto b        = a;
  contiguous.set_time_origin({1700000000, 0.875});
  split.set_time_origin({1700000000, 0.875});
  contiguous.apply(a.data(), a.size(), {1700000011, 0.125});
  split.apply(b.data(), burst, {1700000011, 0.125});
  split.apply(b.data() + burst + gap, b.size() - burst - gap, {1700000011, 0.125 + (burst + gap) / rate});
  TESTASSERT(srsran_vec_avg_power_cf(a.data() + burst + gap, 15) > 1e-6f);
  for (unsigned i = burst + gap; i < b.size(); ++i) {
    TESTASSERT(magnitude(a[i] - b[i]) < 1e-5f);
  }

  // A long idle interval must flush all filter history.
  std::fill(b.begin(), b.end(), 0);
  split.apply(b.data(), b.size(), {1700000012, 0.0});
  TESTASSERT(srsran_vec_avg_power_cf(b.data(), b.size()) == 0);

  // Replaying the same burst later should only reproduce the static response.
  b[burst - 1] = 1.0f;
  split.apply(b.data(), b.size(), {1700000012, 0.125});
  TESTASSERT((magnitude(a[burst + 15] - b[burst + 15]) < 1e-5f) == stationary);
}

static void test_multipath_acquisition()
{
  // The 28.8 MHz SSB on n257 spans several coherence bandwidths of an EPA channel.
  srsran_ssb_t      ssb      = {};
  srsran_ssb_args_t ssb_args = {};
  ssb_args.enable_search     = true;
  ssb_args.enable_encode     = true;
  ssb_args.enable_decode     = true;
  ssb_args.max_srate_hz      = 61.44e6;
  ssb_args.min_scs           = srsran_subcarrier_spacing_120kHz;
  TESTASSERT_SUCCESS(srsran_ssb_init(&ssb, &ssb_args));
  srsran_ssb_cfg_t cfg = {};
  cfg.srate_hz         = ssb_args.max_srate_hz;
  cfg.scs              = ssb_args.min_scs;
  cfg.center_freq_hz   = 27999.84e6;
  cfg.ssb_freq_hz      = cfg.center_freq_hz;
  cfg.pattern          = SRSRAN_SSB_PATTERN_D;
  cfg.duplex_mode      = SRSRAN_DUPLEX_MODE_TDD;
  cfg.enable_multipath = true;
  TESTASSERT_SUCCESS(srsran_ssb_set_cfg(&ssb, &cfg));

  std::vector<cf_t>    samples(cfg.srate_hz / 1000);
  srsran_pbch_msg_nr_t tx = {};
  tx.payload[4]           = 1;
  TESTASSERT_SUCCESS(srsran_ssb_add(&ssb, 1, &tx, samples.data(), samples.data()));
  channel                 dl;
  std::string             error;
  srsran::channel::args_t args;
  args.enable        = true;
  args.fading_enable = true;
  args.fading_model  = "epa0";
  TESTASSERT(dl.init(args, {}, cfg.srate_hz, false, error));
  dl.apply(samples.data(), samples.size(), {});
  srsran_ssb_search_res_t res = {};
  TESTASSERT_SUCCESS(srsran_ssb_search(&ssb, samples.data(), samples.size(), &res));
  TESTASSERT(res.N_id == 1 && res.pbch_msg.crc);
  TESTASSERT(std::memcmp(res.pbch_msg.payload, tx.payload, sizeof(tx.payload)) == 0);
  srsran_ssb_free(&ssb);

  // A selective PDCCH candidate can have coherent pilots within each REG but opposite
  // phases across the allocation. It must pass the DM-RS gate for DCI decoding.
  srsran_dmrs_pdcch_estimator_t pdcch = {};
  pdcch.carrier.scs                   = cfg.scs;
  pdcch.carrier.nof_prb               = 32;
  pdcch.coreset_bw                    = 24;
  pdcch.coreset.duration              = 1;
  std::fill_n(pdcch.coreset.freq_resources, 4, true);
  std::array<cf_t, 24 * 3> lse;
  for (unsigned i = 0; i < lse.size(); ++i) {
    lse[i] = i < lse.size() / 2 ? 1.0f : -1.0f;
  }
  pdcch.lse[0]                        = lse.data();
  srsran_dci_location_t loc           = {};
  loc.L                               = 2;
  srsran_dmrs_pdcch_measure_t measure = {};
  TESTASSERT_SUCCESS(srsran_dmrs_pdcch_get_measure(&pdcch, &loc, &measure));
  TESTASSERT(measure.norm_corr < 0.5f);
  pdcch.enable_multipath = true;
  TESTASSERT_SUCCESS(srsran_dmrs_pdcch_get_measure(&pdcch, &loc, &measure));
  TESTASSERT(measure.norm_corr > 0.99f);
}

int main()
{
  test_awgn();
  test_fading(23.04e6, "epa0", true);
  test_fading(61.44e6, "eva70", false);
  test_fading(491.52e6, "etu300", false);
  test_multipath_acquisition();
  return SRSRAN_SUCCESS;
}
