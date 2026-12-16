// SPDX-License-Identifier: AGPL-3.0-or-later

#include "srsran/common/test_common.h"
#include "srsue/hdr/stack/mac_nr/data_sim_nr.h"
#include <array>
#include <cmath>

using namespace srsue;

static srsran_carrier_nr_t make_carrier()
{
  srsran_carrier_nr_t carrier = {};
  carrier.scs                 = srsran_subcarrier_spacing_30kHz;
  carrier.nof_prb             = 51;
  return carrier;
}

static srsran_duplex_config_nr_t make_duplex()
{
  srsran_duplex_config_nr_t duplex = {};
  duplex.mode                      = SRSRAN_DUPLEX_MODE_TDD;
  duplex.tdd.pattern1.period_ms    = 5;
  duplex.tdd.pattern1.nof_ul_slots = 7;
  return duplex;
}

static int test_rate_estimate()
{
  data_sim_nr_args_t args;
  auto               carrier = make_carrier();
  auto               duplex  = make_duplex();
  TESTASSERT(args.estimate_mbps(carrier, duplex) == 0);

  // n78, 20 MHz: a full 51-PRB slot carries 4612 bytes at MCS 28. There are 1400 UL slots per second.
  args.percent = 100;
  TESTASSERT(std::abs(args.estimate_mbps(carrier, duplex) - 51.6544) < 1e-6);
  args.percent = 90;
  TESTASSERT(std::abs(args.estimate_mbps(carrier, duplex) - 46.48896) < 1e-6);

  // Include the partial slot and both patterns when estimating the available uplink symbols.
  args.percent                       = 100;
  duplex.tdd.pattern1.nof_ul_symbols = 7;
  duplex.tdd.pattern2.period_ms      = 5;
  duplex.tdd.pattern2.nof_ul_slots   = 2;
  TESTASSERT(std::abs(args.estimate_mbps(carrier, duplex) - 36.896 * 0.95) < 1e-6);

  // n257, 50 MHz at 120 kHz, with seven UL slots every 1.25 ms.
  carrier.scs                   = srsran_subcarrier_spacing_120kHz;
  carrier.nof_prb               = 32;
  duplex                        = make_duplex();
  duplex.tdd.pattern1.period_ms = 0;
  duplex.tdd.pattern1.period_us = 1250;
  TESTASSERT(std::abs(args.estimate_mbps(carrier, duplex) - 131.9808) < 1e-6);

  // n3, 20 MHz FDD uses the entire uplink grid.
  carrier.scs     = srsran_subcarrier_spacing_15kHz;
  carrier.nof_prb = 106;
  duplex.mode     = SRSRAN_DUPLEX_MODE_FDD;
  TESTASSERT(std::abs(args.estimate_mbps(carrier, duplex) - 77.896) < 1e-6);
  carrier.nof_prb = 0;
  TESTASSERT(args.estimate_mbps(carrier, duplex) == 0);
  return SRSRAN_SUCCESS;
}

static int test_modes()
{
  data_sim_nr        sim;
  data_sim_nr_args_t args;
  auto               carrier = make_carrier();
  auto               duplex  = make_duplex();
  TESTASSERT(sim.init(args));
  sim.step(1, 4, 0x4601, carrier, duplex);
  TESTASSERT(!sim.active());
  TESTASSERT(sim.buffer_state(4, 11) == 11);
  TESTASSERT(!sim.discard_sdu(4));
  TESTASSERT(!args.set_mode("unknown"));
  args.percent = 101;
  TESTASSERT(!sim.init(args));

  args.percent = 25;
  for (auto name : {"exclusive", "adaptive", "additive"}) {
    TESTASSERT(args.set_mode(name));
    TESTASSERT(std::string(args.mode_name()) == name);
    TESTASSERT(sim.init(args));
    sim.step(1, 0, 0x4601, carrier, duplex);
    TESTASSERT(!sim.active());
    sim.step(1, 4, 0, carrier, duplex);
    TESTASSERT(!sim.active());
    sim.step(0, 4, 0x4601, carrier, duplex);
    TESTASSERT(sim.buffer_state(4, 0) == 0); // Two downlink slots.
    sim.step(1, 4, 0x4601, carrier, duplex);
    uint32_t demand = sim.buffer_state(4, 0);
    TESTASSERT(demand > 0);
    TESTASSERT(sim.buffer_state(1, 7) == 7);
    TESTASSERT(!sim.discard_sdu(1));
    TESTASSERT(sim.discard_sdu(4) == (args.mode == data_sim_nr_args_t::mode_t::exclusive));
    bool adaptive = args.mode == data_sim_nr_args_t::mode_t::adaptive;
    TESTASSERT(sim.buffer_state(4, 10) == (adaptive ? demand : demand + 10));
    TESTASSERT(sim.buffer_state(4, demand * 2) == (adaptive ? demand * 2 : demand * 3));

    // A real grant consumes the baseline only in adaptive and exclusive modes.
    sim.grant(3, 25, 14, 2000, 2000, 0, false);
    TESTASSERT((sim.buffer_state(4, 0) > 0) == (args.mode == data_sim_nr_args_t::mode_t::additive));
    sim.grant(4, 30, 14, 2400, 1100, 1290, false);
    TESTASSERT(sim.buffer_state(4, 0) == 0);
    sim.grant(5, 30, 14, 2400, 1100, 1290, true);
    auto m = sim.take_metrics();
    TESTASSERT(m.pusch_slots == 3 && m.retx == 1 && m.prbs == 85);
    TESTASSERT(m.rlc_bytes == 3100 && m.padding_bytes == 1290);
    TESTASSERT(m.granted == 85 * 14);
    TESTASSERT(sim.take_metrics().duration_ms == 0);
    sim.step(2, 0, 0x4601, carrier, duplex);
    TESTASSERT(!sim.active() && !sim.discard_sdu(4));
    TESTASSERT(sim.buffer_state(4, 5) == 5);
  }
  return SRSRAN_SUCCESS;
}

static int test_grid()
{
  auto               carrier = make_carrier();
  auto               duplex  = make_duplex();
  data_sim_nr        sim;
  data_sim_nr_args_t args;
  args.percent = 25;
  TESTASSERT(sim.init(args));
  // Include an SFN wrap. 100 ms provides 140 full uplink slots, of which 35 are requested.
  for (uint32_t tti = 10200; tti < 10300; ++tti) {
    sim.step(tti % 10240, 4, 0x4601, carrier, duplex);
    if (sim.buffer_state(4, 0) > 0) {
      sim.grant(2 * (tti % 10240), 51, 14, 4612, 0, 4609, false);
    }
  }
  auto m = sim.take_metrics();
  TESTASSERT(m.duration_ms == 100 && m.ul_slots == 140);
  TESTASSERT(m.available == 140 * 51 * 14);
  TESTASSERT(m.granted * 4 == m.available);
  TESTASSERT(sim.buffer_state(4, 0) == 0);

  // Include partial UL slots and a second pattern.
  duplex.tdd.pattern1.nof_ul_symbols = 3;
  duplex.tdd.pattern2.period_ms      = 5;
  duplex.tdd.pattern2.nof_ul_slots   = 2;
  for (uint32_t tti = 0; tti < 10; ++tti) {
    sim.step(tti, 4, 0x4601, carrier, duplex);
  }
  m = sim.take_metrics();
  TESTASSERT(m.available == (9 * 14 + 3) * 51 && m.ul_slots == 10);
  sim.step(0, 4, 0x4602, carrier, duplex);
  TESTASSERT(sim.buffer_state(4, 0) == 0);
  for (uint32_t tti = 0; tti < 1000; ++tti) {
    sim.step(tti, 4, 0x4602, carrier, duplex);
  }
  uint32_t bounded = sim.buffer_state(4, 0);
  TESTASSERT(bounded > 0);
  sim.step(1000, 4, 0x4602, carrier, duplex);
  sim.step(1001, 4, 0x4602, carrier, duplex);
  TESTASSERT(sim.buffer_state(4, 0) == bounded);
  carrier.nof_prb = 24;
  sim.step(0, 4, 0x4602, carrier, duplex);
  TESTASSERT(sim.buffer_state(4, 0) == 0);

  // An FR2 frame includes eight 1.25 ms periods at 120 kHz SCS.
  carrier.scs                   = srsran_subcarrier_spacing_120kHz;
  carrier.nof_prb               = 32;
  duplex                        = make_duplex();
  duplex.tdd.pattern1.period_ms = 0;
  duplex.tdd.pattern1.period_us = 1250;
  for (uint32_t tti = 0; tti < 10; ++tti) {
    sim.step(tti, 4, 0x4602, carrier, duplex);
  }
  m = sim.take_metrics();
  TESTASSERT(m.duration_ms == 10 && m.ul_slots == 56 && m.available == 56 * 14 * 32);
  return SRSRAN_SUCCESS;
}

static int test_reporting_interval()
{
  data_sim_nr        sim;
  data_sim_nr_args_t args;
  auto               carrier = make_carrier();
  auto               duplex  = make_duplex();
  carrier.scs                = srsran_subcarrier_spacing_15kHz;
  duplex.mode                = SRSRAN_DUPLEX_MODE_FDD;
  args.percent               = 100;
  TESTASSERT(sim.init(args));

  // Four subframes of lookahead, one SFN wrap and two consecutive reporting intervals.
  for (uint32_t i = 0; i < 2000; ++i) {
    uint32_t tti   = (10000 + i) % 10240;
    uint32_t slot  = (tti + 4) % 10240;
    bool     ready = sim.step(tti, 4, 0x4601, carrier, duplex);
    sim.grant(slot, 51, 14, 4612, 0, 4609, false);
    sim.encoded(slot, 1000, true, true);
    TESTASSERT(ready == (i % 1000 == 999));
    if (ready) {
      auto m = sim.take_metrics();
      TESTASSERT(m.duration_ms == 1000 && m.ul_slots == 1000);
      TESTASSERT(m.pusch_slots == (i == 999 ? 996 : 1000));
      TESTASSERT(m.granted == m.pusch_slots * 51 * 14);
      TESTASSERT(m.encoded == m.pusch_slots && m.cache_hits == m.encoded && m.encode_ns == 1000 * m.encoded);
    }
  }
  // Never carry a previous connection's lookahead into a new session.
  sim.reset();
  sim.encoded(1760, 1000, true, true);
  sim.step(1760, 4, 0x4602, carrier, duplex);
  auto m = sim.take_metrics();
  TESTASSERT(m.pusch_slots == 0 && m.encoded == 0);
  return SRSRAN_SUCCESS;
}

static int test_radio_clock_change()
{
  data_sim_nr        sim;
  data_sim_nr_args_t args;
  auto               carrier = make_carrier();
  auto               duplex  = make_duplex();
  args.percent               = 25;
  TESTASSERT(sim.init(args));

  // The synchronizer can repeat the last known subframe while reacquiring the signal.
  sim.step(1, 4, 0x4601, carrier, duplex);
  uint32_t demand = sim.buffer_state(4, 0);
  TESTASSERT(demand > 0);
  sim.step(1, 4, 0x4601, carrier, duplex);
  TESTASSERT(sim.buffer_state(4, 0) == demand);

  // Resynchronize without changing the C-RNTI. Neither demand nor pending grants carry over.
  sim.grant(2003, 51, 14, 4612, 0, 4609, false);
  sim.step(5000, 4, 0x4601, carrier, duplex);
  TESTASSERT(sim.buffer_state(4, 0) == 0);
  sim.step(5001, 4, 0x4601, carrier, duplex);
  TESTASSERT(sim.buffer_state(4, 0) == demand);
  sim.grant(10003, 51, 14, 4612, 0, 4609, false);
  TESTASSERT(sim.buffer_state(4, 0) == 0);
  auto m = sim.take_metrics();
  TESTASSERT(m.duration_ms == 2 && m.ul_slots == 1 && m.pusch_slots == 1 && m.granted == 51 * 14);
  TESTASSERT(sim.take_metrics().pusch_slots == 0);
  return SRSRAN_SUCCESS;
}

static int test_adaptive_recovery()
{
  data_sim_nr        sim;
  data_sim_nr_args_t args;
  auto               carrier = make_carrier();
  auto               duplex  = make_duplex();
  carrier.scs                = srsran_subcarrier_spacing_15kHz;
  duplex.mode                = SRSRAN_DUPLEX_MODE_FDD;
  args.percent               = 1;
  args.mode                  = data_sim_nr_args_t::mode_t::adaptive;
  TESTASSERT(sim.init(args));

  // A sustained real burst must not suppress a low baseline for seconds after it ends.
  for (uint32_t tti = 0; tti < 25; ++tti) {
    sim.step(tti, 4, 0x4601, carrier, duplex);
    sim.grant(tti, 51, 14, 4612, 4609, 0, false);
    TESTASSERT(sim.buffer_state(4, 0) == 0);
  }
  for (uint32_t tti = 25; tti < 36; ++tti) {
    sim.step(tti, 4, 0x4601, carrier, duplex);
  }
  TESTASSERT(sim.buffer_state(4, 0) > 0);

  // A grant carrying mostly padding must still pay for that padding, even with a small SDU.
  sim.grant(36, 51, 14, 4612, 100, 4508, false);
  for (uint32_t tti = 36; tti < 56; ++tti) {
    sim.step(tti, 4, 0x4601, carrier, duplex);
  }
  TESTASSERT(sim.buffer_state(4, 0) == 0);
  return SRSRAN_SUCCESS;
}

static int test_full_buffer()
{
  data_sim_nr        sim;
  data_sim_nr_args_t args;
  args.percent = 100;
  TESTASSERT(sim.init(args));
  sim.step(1, 4, 0x4601, make_carrier(), make_duplex());
  std::array<uint8_t, 128> a = {}, b = {};
  sim.fill_padding(a.data(), a.size());
  sim.fill_padding(b.data(), b.size());
  TESTASSERT(a == b);
  for (uint32_t n = 0; n < 100; n++) {
    sim.grant(3 + n, 51, 14, 4612, 0, 4609, false);
    TESTASSERT(sim.buffer_state(4, 0) > 150000);
  }
  ++args.seed;
  TESTASSERT(sim.init(args));
  sim.fill_padding(b.data(), b.size());
  TESTASSERT(a != b);
  return SRSRAN_SUCCESS;
}

int main()
{
  TESTASSERT(test_rate_estimate() == SRSRAN_SUCCESS);
  TESTASSERT(test_modes() == SRSRAN_SUCCESS);
  TESTASSERT(test_grid() == SRSRAN_SUCCESS);
  TESTASSERT(test_reporting_interval() == SRSRAN_SUCCESS);
  TESTASSERT(test_radio_clock_change() == SRSRAN_SUCCESS);
  TESTASSERT(test_adaptive_recovery() == SRSRAN_SUCCESS);
  TESTASSERT(test_full_buffer() == SRSRAN_SUCCESS);
  return SRSRAN_SUCCESS;
}
