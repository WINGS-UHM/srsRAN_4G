// SPDX-License-Identifier: AGPL-3.0-or-later

#include "srsran/common/test_common.h"
#include "srsue/hdr/phy/nr/ulsch_cache.h"

using namespace srsue::nr;

int main()
{
  srsran_sch_nr_t        sch       = {};
  srsran_sch_nr_args_t   args      = {};
  srsran_sch_cfg_t       cfg       = {};
  srsran_softbuffer_tx_t reference = {};
  TESTASSERT(srsran_sch_nr_init_tx(&sch, &args) == SRSRAN_SUCCESS);
  TESTASSERT(srsran_softbuffer_tx_init_guru(
                 &reference, SRSRAN_SCH_NR_MAX_NOF_CB_LDPC, SRSRAN_LDPC_MAX_LEN_ENCODED_CB) == SRSRAN_SUCCESS);

  ulsch_cache worker;
  TESTASSERT(worker.init());
  static uint8_t  bytes[SRSRAN_SLOT_MAX_NOF_BITS_NR / 8] = {};
  static uint8_t  expected[SRSRAN_SLOT_MAX_NOF_BITS_NR]  = {};
  static uint8_t  actual[SRSRAN_SLOT_MAX_NOF_BITS_NR]    = {};
  srsran_sch_tb_t tb                                     = {};
  tb.N_L                                                 = 1;
  tb.enabled                                             = true;
  tb.R                                                   = 948.0 / 1024;
  tb.mod                                                 = SRSRAN_MOD_64QAM;
  tb.softbuffer.tx                                       = &reference;
  TESTASSERT(!worker.select(tb, bytes));
  tb.tbs = -8;
  TESTASSERT(!worker.select(tb, bytes));
  tb.tbs = SRSRAN_SLOT_MAX_NOF_BITS_NR + 8;
  TESTASSERT(!worker.select(tb, bytes) && tb.softbuffer.tx == &reference);

  struct grant_t {
    uint32_t prbs;
    uint8_t  bsr;
    uint32_t rv;
    bool     hit;
  };
  const grant_t grants[] = {{51, 31, 0, false},
                            {25, 31, 0, false},
                            {46, 31, 0, false},
                            {43, 31, 0, false},
                            {51, 31, 2, true},  // Keep the most recent grant when the next block evicts an entry.
                            {51, 30, 0, false}, // Changed BSR with identical size and padding.
                            {43, 31, 3, true},
                            {51, 31, 1, true},
                            {25, 31, 2, false},
                            {25, 31, 3, true}};
  for (const auto& grant : grants) {
    bytes[1]         = grant.bsr;
    tb.rv            = grant.rv;
    tb.tbs           = srsran_ra_nr_tbs(132 * grant.prbs, 1.0, tb.R, 6, 1);
    tb.nof_bits      = 6 * (132 * grant.prbs - grant.rv);
    tb.softbuffer.tx = &reference;
    sch.tx_cache     = nullptr;
    TESTASSERT(srsran_ulsch_nr_encode(&sch, &cfg, &tb, bytes, expected) == SRSRAN_SUCCESS);
    sch.tx_cache = worker.select(tb, bytes);
    TESTASSERT(sch.tx_cache && tb.softbuffer.tx != &reference);
    TESTASSERT(srsran_ulsch_nr_encode(&sch, &cfg, &tb, bytes, actual) == SRSRAN_SUCCESS);
    TESTASSERT(sch.tx_cache->hit == grant.hit);
    TESTASSERT(std::memcmp(expected, actual, tb.nof_bits) == 0);
  }
  srsran_softbuffer_tx_free(&reference);
  srsran_sch_nr_free(&sch);
  return SRSRAN_SUCCESS;
}
