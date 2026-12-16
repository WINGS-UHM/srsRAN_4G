// SPDX-License-Identifier: AGPL-3.0-or-later

#ifndef SRSUE_NR_ULSCH_CACHE_H
#define SRSUE_NR_ULSCH_CACHE_H

#include "srsran/srsran.h"
#include <array>
#include <cstring>

namespace srsue {
namespace nr {

/// Worker-local encoded blocks for recurring padding grants. HARQ keeps the original
/// MAC PDUs, so a retransmission can be encoded by any worker after cache eviction.
class ulsch_cache
{
public:
  ulsch_cache()                              = default;
  ulsch_cache(const ulsch_cache&)            = delete;
  ulsch_cache& operator=(const ulsch_cache&) = delete;

  ~ulsch_cache()
  {
    for (auto& entry : entries) {
      srsran_softbuffer_tx_free(&entry.buffer);
    }
  }

  bool init()
  {
    for (auto& entry : entries) {
      if (srsran_softbuffer_tx_init_guru(
              &entry.buffer, SRSRAN_SCH_NR_MAX_NOF_CB_LDPC, SRSRAN_LDPC_MAX_LEN_ENCODED_CB) != SRSRAN_SUCCESS) {
        return false;
      }
    }
    return true;
  }

  /// Bind the current TB to a matching entry or the least recently used buffer.
  /// The encoder also verifies the base graph and marks the entry valid only on success.
  srsran_sch_nr_tx_cache_t* select(srsran_sch_tb_t& tb, const uint8_t* payload)
  {
    if (!payload || tb.tbs <= 0 || tb.tbs % 8 != 0 || static_cast<size_t>(tb.tbs / 8) > sizeof(entries[0].key.data)) {
      return nullptr;
    }

    auto* selected = &entries.front();
    for (auto& entry : entries) {
      if (entry.key.softbuffer && entry.key.tbs == tb.tbs && std::memcmp(entry.key.data, payload, tb.tbs / 8) == 0) {
        selected = &entry;
        break;
      }
      if (entry.last_use < selected->last_use) {
        selected = &entry;
      }
    }
    selected->last_use = ++counter;
    tb.softbuffer.tx   = &selected->buffer;
    return &selected->key;
  }

private:
  struct entry_t {
    srsran_softbuffer_tx_t   buffer   = {};
    srsran_sch_nr_tx_cache_t key      = {};
    uint64_t                 last_use = 0;
  };

  // Reserve common full, reduced and control-sharing allocations before transmission.
  std::array<entry_t, 4> entries;
  uint64_t               counter = 0;
};

} // namespace nr
} // namespace srsue

#endif // SRSUE_NR_ULSCH_CACHE_H
