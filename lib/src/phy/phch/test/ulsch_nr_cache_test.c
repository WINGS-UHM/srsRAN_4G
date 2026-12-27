// SPDX-License-Identifier: AGPL-3.0-or-later

#include "srsran/common/test_common.h"
#include "srsran/phy/phch/ra_nr.h"
#include "srsran/phy/phch/sch_nr.h"
#include "srsran/phy/utils/vector.h"
#include <string.h>

static uint8_t                  payload[SRSRAN_SLOT_MAX_NOF_BITS_NR / 8];
static uint8_t                  expected[SRSRAN_SLOT_MAX_NOF_BITS_NR];
static uint8_t                  actual[SRSRAN_SLOT_MAX_NOF_BITS_NR];
static srsran_sch_nr_tx_cache_t cache;
static srsran_softbuffer_tx_t   reference;
static srsran_softbuffer_tx_t   cached;

static int check_encode(srsran_sch_nr_t* sch, srsran_sch_tb_t tb, bool expect_hit)
{
  srsran_sch_cfg_t cfg = {};
  sch->tx_cache        = NULL;
  tb.softbuffer.tx     = &reference;
  TESTASSERT(srsran_ulsch_nr_encode(sch, &cfg, &tb, payload, expected) == SRSRAN_SUCCESS);

  sch->tx_cache    = &cache;
  tb.softbuffer.tx = &cached;
  TESTASSERT(srsran_ulsch_nr_encode(sch, &cfg, &tb, payload, actual) == SRSRAN_SUCCESS);
  TESTASSERT(cache.hit == expect_hit);
  TESTASSERT(memcmp(expected, actual, tb.nof_bits) == 0);
  return SRSRAN_SUCCESS;
}

int main(void)
{
  srsran_sch_nr_t      sch  = {};
  srsran_sch_nr_args_t args = {};
  TESTASSERT(srsran_sch_nr_init_tx(&sch, &args) == SRSRAN_SUCCESS);
  TESTASSERT(srsran_softbuffer_tx_init_guru(
                 &reference, SRSRAN_SCH_NR_MAX_NOF_CB_LDPC, SRSRAN_LDPC_MAX_LEN_ENCODED_CB) == SRSRAN_SUCCESS);
  TESTASSERT(srsran_softbuffer_tx_init_guru(&cached, SRSRAN_SCH_NR_MAX_NOF_CB_LDPC, SRSRAN_LDPC_MAX_LEN_ENCODED_CB) ==
             SRSRAN_SUCCESS);
  for (uint32_t i = 0; i < sizeof(payload); ++i) {
    payload[i] = (uint8_t)(37 * i + 1);
  }
  srsran_sch_tb_t tb      = {};
  tb.N_L                  = 1;
  tb.enabled              = true;
  tb.R                    = 948.0 / 1024;
  tb.mod                  = SRSRAN_MOD_64QAM;
  const uint32_t widths[] = {1, 12, 51, 133, 273};
  for (uint32_t i = 0; i < sizeof(widths) / sizeof(widths[0]); ++i) {
    tb.tbs = srsran_ra_nr_tbs(132 * widths[i], 1.0, tb.R, 6, 1);
    for (int rv = 0; rv < 4; ++rv) {
      tb.rv = rv;
      // Different amounts of UCI leave different numbers of bits for UL-SCH.
      tb.nof_bits = 6 * (132 * widths[i] - rv);
      TESTASSERT(check_encode(&sch, tb, rv != 0) == SRSRAN_SUCCESS);
    }
    payload[1] ^= 1; // A changed short BSR must invalidate the entire block.
    TESTASSERT(check_encode(&sch, tb, false) == SRSRAN_SUCCESS);
    TESTASSERT(check_encode(&sch, tb, true) == SRSRAN_SUCCESS);
    payload[tb.tbs / 8 - 1] ^= 1;
    TESTASSERT(check_encode(&sch, tb, false) == SRSRAN_SUCCESS);
  }

  // The same TBS and bytes can require different base graphs.
  tb.tbs      = 1024;
  tb.nof_bits = 3072;
  tb.mod      = SRSRAN_MOD_QPSK;
  tb.rv       = 0;
  TESTASSERT(check_encode(&sch, tb, false) == SRSRAN_SUCCESS);
  tb.R = 0.5;
  TESTASSERT(check_encode(&sch, tb, false) == SRSRAN_SUCCESS);
  TESTASSERT(check_encode(&sch, tb, true) == SRSRAN_SUCCESS);
  cache.softbuffer = &reference;
  TESTASSERT(check_encode(&sch, tb, false) == SRSRAN_SUCCESS);
  srsran_softbuffer_tx_free(&reference);
  srsran_softbuffer_tx_free(&cached);
  srsran_sch_nr_free(&sch);
  return SRSRAN_SUCCESS;
}
