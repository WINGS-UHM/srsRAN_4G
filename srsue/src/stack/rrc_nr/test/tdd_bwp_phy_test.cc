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

#include "srsran/common/phy_cfg_nr.h"
#include "srsran/common/test_common.h"
#include "srsran/phy/gnb/gnb_dl.h"
#include "srsran/phy/gnb/gnb_ul.h"
#include "srsran/phy/phch/ra_nr.h"
#include "srsran/phy/ue/ue_dl_nr.h"
#include "srsran/phy/ue/ue_ul_nr.h"
#include "srsran/phy/utils/vector.h"
#include "srsue/hdr/phy/nr/worker_pool.h"
#include <array>
#include <chrono>
#include <condition_variable>
#include <vector>

namespace {

// Capture the real worker pool output. Only the MAC buffer provider and radio endpoints are substitutes.
class worker_test final : public srsue::stack_interface_phy_nr, public srsran::phy_common_interface
{
public:
  worker_test(srsran_softbuffer_tx_t& encoder_, srsran_softbuffer_rx_t& decoder_) :
    workers(srslog::fetch_basic_logger("TEST"), 2), encoder(encoder_), decoder(decoder_)
  {
  }

  ~worker_test() { workers.stop(); }

  void init(const srsran::phy_cfg_nr_t& initial, const srsran::phy_cfg_nr_t& cfg)
  {
    srsue::phy_args_nr_t args = {};
    args.srate_hz             = cfg.carrier.fft_size * SRSRAN_SUBC_SPACING_NR(cfg.carrier.scs);
    args.max_nof_prb          = initial.carrier.nof_prb;
    args.nof_phy_threads      = 2;
    args.workers_thread_prio  = 0;
    args.fixed_sr.clear();
    TESTASSERT(workers.init(args, *this, this));
    TESTASSERT(workers.set_config(initial, true));
    TESTASSERT(workers.set_config(cfg, true));
  }

  void run(const srsran::phy_cfg_nr_t& cfg,
           uint32_t                    dl,
           uint32_t                    ul,
           const std::vector<cf_t>&    rx,
           const std::vector<uint8_t>& expected,
           const std::vector<uint8_t>& payload,
           cf_t*                       output)
  {
    const auto&    carrier = cfg.carrier;
    const uint32_t delay   = srsue::nr::tx_delay_slots(carrier.scs);
    dl_slot                = dl;
    ul_slot                = ul;
    received.reset();
    transmitted = false;
    tx_payload.clear();
    TESTASSERT(payload.size() <= tx_payload.get_tailroom());
    std::copy(payload.begin(), payload.end(), tx_payload.msg);
    tx_payload.N_bytes = payload.size();
    // Process the DCI slot and all intermediate slots, including any change of CP length.
    for (uint32_t slot = dl; slot + delay <= ul; ++slot) {
      auto* worker = workers.wait_worker(slot);
      TESTASSERT(worker);
      uint32_t count = srsran_slot_len_nr(slot, carrier.scs, carrier.fft_size);
      TESTASSERT(worker->get_buffer_len() >= count);
      if (slot == dl) {
        srsran_vec_cf_copy(worker->get_buffer(0, 0), rx.data(), count);
      } else {
        srsran_vec_cf_zero(worker->get_buffer(0, 0), count);
      }
      worker_context_t context;
      context.sf_idx     = slot;
      context.worker_ptr = worker;
      context.last       = true;
      worker->set_context(context);
      std::unique_lock<std::mutex> lock(mutex);
      ready = false;
      workers.start_worker(worker);
      TESTASSERT(done.wait_for(lock, std::chrono::seconds(5), [this]() { return ready; }));
      TESTASSERT(tx_samples.size() == srsran_slot_len_nr(slot + delay, carrier.scs, carrier.fft_size));
      TESTASSERT(transmitted == (slot + delay == ul));
    }
    TESTASSERT(received && received->N_bytes == expected.size());
    TESTASSERT(std::equal(expected.begin(), expected.end(), received->msg));
    TESTASSERT(transmitted && enabled);
    srsran_vec_cf_copy(output, tx_samples.data(), tx_samples.size());
  }

  void restore(const srsran::phy_cfg_nr_t& initial)
  {
    workers.clear_pending_grants();
    TESTASSERT(workers.set_config(initial, true));
  }

private:
  sched_rnti_t get_dl_sched_rnti_nr(uint32_t tti) override
  {
    return {static_cast<uint16_t>(tti == dl_slot ? 0x4601 : SRSRAN_INVALID_RNTI), srsran_rnti_type_c};
  }

  sched_rnti_t get_ul_sched_rnti_nr(uint32_t) override { return {0x4601, srsran_rnti_type_c}; }

  void new_grant_dl(uint32_t, const mac_nr_grant_dl_t& grant, tb_action_dl_t* action) override
  {
    TESTASSERT(grant.tti == dl_slot && grant.rnti == 0x4601);
    srsran_softbuffer_rx_reset(&decoder);
    action->tb.enabled    = true;
    action->tb.softbuffer = &decoder;
  }

  void tb_decoded(uint32_t, const mac_nr_grant_dl_t&, tb_action_dl_result_t tb) override
  {
    TESTASSERT(tb.ack && tb.rx_slot_idx == dl_slot);
    received = std::move(tb.payload);
  }

  void new_grant_ul(uint32_t, const mac_nr_grant_ul_t& grant, tb_action_ul_t* action) override
  {
    TESTASSERT(grant.tti == ul_slot && grant.rnti == 0x4601 && grant.tbs == tx_payload.N_bytes);
    srsran_softbuffer_tx_reset(&encoder);
    action->tb.enabled    = true;
    action->tb.softbuffer = &encoder;
    action->tb.payload    = &tx_payload;
    transmitted           = true;
  }

  void worker_end(const worker_context_t&, const bool& tx_enable, srsran::rf_buffer_t& buffer) override
  {
    std::lock_guard<std::mutex> lock(mutex);
    enabled = tx_enable;
    tx_samples.assign(buffer.get(0), buffer.get(0) + buffer.get_nof_samples());
    ready = true;
    done.notify_one();
  }

  void run_tti(uint32_t, uint32_t) override {}
  void in_sync() override {}
  void out_of_sync() override {}
  void set_phy_config_complete(bool) override {}
  void cell_search_found_cell(const cell_search_result_t&) override {}
  void cell_select_completed(const cell_select_result_t&) override {}
  void prach_sent(uint32_t, uint32_t, uint32_t, uint32_t, uint32_t) override {}
  bool sr_opportunity(uint32_t, uint32_t, bool, bool) override { return false; }

  srsue::nr::worker_pool       workers;
  srsran_softbuffer_tx_t&      encoder;
  srsran_softbuffer_rx_t&      decoder;
  uint32_t                     dl_slot = 0;
  uint32_t                     ul_slot = 0;
  srsran::unique_byte_buffer_t received;
  srsran::byte_buffer_t        tx_payload;
  bool                         transmitted = false;
  std::mutex                   mutex;
  std::condition_variable      done;
  bool                         ready   = false;
  bool                         enabled = false;
  std::vector<cf_t>            tx_samples;
};

class bwp_loopback
{
public:
  int init(const srsran::phy_cfg_nr_t& cfg, const srsran::phy_cfg_nr_t& common)
  {
    const auto& carrier = cfg.carrier;
    // Allocate for the original 30 kHz BWP and reconfigure the UE without changing its sample clock.
    const uint32_t max_prb = std::max(cfg.initial_bwp_prb, carrier.nof_prb);
    const uint32_t srate   = carrier.fft_size * SRSRAN_SUBC_SPACING_NR(carrier.scs);
    samples.resize(srate / 1000);
    cf_t*                  ports[SRSRAN_MAX_PORTS] = {samples.data()};
    srsran_ue_dl_nr_args_t rx                      = {};
    rx.nof_rx_antennas                             = 1;
    rx.nof_max_prb = rx.pdsch.max_prb = max_prb;
    TESTASSERT(srsran_ue_dl_nr_init(&ue_dl, ports, &rx) == SRSRAN_SUCCESS);
    srsran_ue_ul_nr_args_t tx = {};
    tx.nof_max_prb = tx.pusch.max_prb = max_prb;
    TESTASSERT(srsran_ue_ul_nr_init(&ue_ul, samples.data(), &tx) == SRSRAN_SUCCESS);
    initial = common.carrier;
    TESTASSERT(set_ue_carrier(initial) == SRSRAN_SUCCESS);
    TESTASSERT(set_ue_carrier(carrier) == SRSRAN_SUCCESS);

    srsran_gnb_dl_args_t down = {};
    down.nof_tx_antennas      = 1;
    down.nof_max_prb = down.pdsch.max_prb = carrier.nof_prb;
    down.scs                              = carrier.scs;
    down.srate_hz                         = srate;
    TESTASSERT(srsran_gnb_dl_init(&gnb_dl, ports, &down) == SRSRAN_SUCCESS);
    TESTASSERT(srsran_gnb_dl_set_carrier(&gnb_dl, &carrier) == SRSRAN_SUCCESS);
    srsran_gnb_ul_args_t up = {};
    up.nof_max_prb = up.pusch.max_prb = carrier.nof_prb;
    TESTASSERT(srsran_gnb_ul_init(&gnb_ul, samples.data(), &up) == SRSRAN_SUCCESS);
    TESTASSERT(srsran_gnb_ul_set_carrier(&gnb_ul, &carrier) == SRSRAN_SUCCESS);
    auto dci_cfg = cfg.get_dci_cfg();
    TESTASSERT(srsran_gnb_dl_set_pdcch_config(&gnb_dl, &cfg.pdcch, &dci_cfg) == SRSRAN_SUCCESS);
    TESTASSERT(srsran_ue_dl_nr_set_pdcch_config(&ue_dl, &cfg.pdcch, &dci_cfg) == SRSRAN_SUCCESS);

    // Use the library gNB for channel coding. Its legacy RF path has no slot argument.
    auto mod                  = gnb_dl.fft[0].cfg;
    mod.nr_scs                = carrier.scs;
    mod.symbol_sz             = carrier.fft_size;
    mod.grid_offset           = carrier.grid_offset;
    mod.phase_compensation_hz = carrier.dl_center_frequency_hz;
    TESTASSERT(srsran_ofdm_tx_init_cfg(&gnb_dl.fft[0], &mod) == SRSRAN_SUCCESS);
    auto demod                  = gnb_ul.fft.cfg;
    demod.nr_scs                = carrier.scs;
    demod.symbol_sz             = carrier.fft_size;
    demod.grid_offset           = carrier.grid_offset;
    demod.phase_compensation_hz = carrier.ul_center_frequency_hz;
    TESTASSERT(srsran_ofdm_rx_init_cfg(&gnb_ul.fft, &demod) == SRSRAN_SUCCESS);
    TESTASSERT(srsran_softbuffer_tx_init_guru(
                   &encoder, SRSRAN_SCH_NR_MAX_NOF_CB_LDPC, SRSRAN_LDPC_MAX_LEN_ENCODED_CB) == SRSRAN_SUCCESS);
    TESTASSERT(srsran_softbuffer_rx_init_guru(
                   &decoder, SRSRAN_SCH_NR_MAX_NOF_CB_LDPC, SRSRAN_LDPC_MAX_LEN_ENCODED_CB) == SRSRAN_SUCCESS);
    worker = std::make_unique<worker_test>(encoder, decoder);
    worker->init(common, cfg);
    return SRSRAN_SUCCESS;
  }

  int run(const srsran::phy_cfg_nr_t& cfg, uint32_t index, uint32_t mcs)
  {
    const uint16_t    rnti         = 0x4601;
    const uint32_t    search_space = 2;
    srsran_slot_cfg_t dl           = {};
    dl.idx                         = index;
    TESTASSERT(srsran_duplex_nr_is_dl(&cfg.duplex, cfg.carrier.scs, dl.idx));
    srsran::bounded_vector<srsran_dci_location_t, SRSRAN_SEARCH_SPACE_MAX_NOF_CANDIDATES_NR> candidates;
    uint32_t level = cfg.carrier.nof_prb < 24 ? 0 : 1;
    TESTASSERT(cfg.get_dci_locations(dl.idx, rnti, search_space, level, candidates) && candidates.size() >= 2);
    srsran_dci_dl_nr_t assignment = {};
    srsran_dci_ul_nr_t grant      = {};
    TESTASSERT(cfg.get_dci_ctx_pdsch_rnti_c(search_space, candidates[0], rnti, assignment.ctx));
    TESTASSERT(cfg.get_dci_ctx_pusch_rnti_c(search_space, candidates[1], rnti, grant.ctx));
    assignment.bwp_id = grant.bwp_id = cfg.active_bwp_id;
    assignment.mcs = grant.mcs = mcs;
    // Alternate between the lower and upper portion of the active BWP.
    uint32_t length                  = std::min(12U, cfg.carrier.nof_prb / 2);
    uint32_t start_prb               = index % 2 == 0 ? 3 : cfg.carrier.nof_prb - length;
    assignment.freq_domain_assigment = grant.freq_domain_assigment = (length - 1) * cfg.carrier.nof_prb + start_prb;

    TESTASSERT(srsran_gnb_dl_base_zero(&gnb_dl) == SRSRAN_SUCCESS);
    TESTASSERT(srsran_gnb_dl_pdcch_put_dl(&gnb_dl, &dl, &assignment) == SRSRAN_SUCCESS);
    TESTASSERT(srsran_gnb_dl_pdcch_put_ul(&gnb_dl, &dl, &grant) == SRSRAN_SUCCESS);
    srsran_sch_cfg_nr_t pdsch = {};
    TESTASSERT(cfg.get_pdsch_cfg(dl, assignment, pdsch));
    srsran_softbuffer_tx_reset(&encoder);
    pdsch.grant.tb[0].softbuffer.tx = &encoder;
    std::vector<uint8_t> source(pdsch.grant.tb[0].tbs / 8);
    TESTASSERT(!source.empty());
    for (uint32_t i = 0; i < source.size(); ++i) {
      source[i] = (37 * i + index) & 0xff;
    }
    uint8_t* data[SRSRAN_MAX_TB] = {source.data()};
    TESTASSERT(srsran_gnb_dl_pdsch_put(&gnb_dl, &dl, &pdsch, data) == SRSRAN_SUCCESS);
    srsran_ofdm_set_nr_slot(&gnb_dl.fft[0], dl.idx);
    srsran_ofdm_tx_sf(&gnb_dl.fft[0]);

    const auto rx       = samples;
    const auto downlink = source;
    srsran_ue_dl_nr_estimate_fft(&ue_dl, &dl);
    srsran_dci_dl_nr_t received_dl = {};
    srsran_dci_ul_nr_t received_ul = {};
    TESTASSERT(srsran_ue_dl_nr_find_dl_dci(&ue_dl, &dl, rnti, srsran_rnti_type_c, &received_dl, 1) == 1);
    TESTASSERT(srsran_ue_dl_nr_find_ul_dci(&ue_dl, &dl, rnti, srsran_rnti_type_c, &received_ul, 1) == 1);
    TESTASSERT(received_dl.bwp_id == cfg.active_bwp_id && received_ul.bwp_id == cfg.active_bwp_id);
    TESTASSERT(received_dl.mcs == mcs && received_ul.mcs == mcs);
    srsran_sch_cfg_nr_t decoded = {};
    TESTASSERT(cfg.get_pdsch_cfg(dl, received_dl, decoded));
    TESTASSERT(decoded.grant.tb[0].tbs == static_cast<int>(source.size() * 8));
    std::vector<uint8_t>  result(source.size());
    srsran_pdsch_res_nr_t down = {};
    down.tb[0].payload         = result.data();
    srsran_softbuffer_rx_reset(&decoder);
    decoded.grant.tb[0].softbuffer.rx = &decoder;
    TESTASSERT(srsran_ue_dl_nr_decode_pdsch(&ue_dl, &dl, &decoded, &down) == SRSRAN_SUCCESS);
    TESTASSERT(down.tb[0].crc && result == source);

    srsran_sch_cfg_nr_t pusch = {};
    TESTASSERT(cfg.get_pusch_cfg(dl, received_ul, pusch));
    TESTASSERT(pusch.grant.k == (cfg.carrier.scs == srsran_subcarrier_spacing_60kHz ? 8U : 4U));
    srsran_slot_cfg_t ul = {};
    ul.idx               = dl.idx + pusch.grant.k;
    TESTASSERT(srsran_duplex_nr_ul_symbols(&cfg.duplex, cfg.carrier.scs, ul.idx) == 14);
    source.resize(pusch.grant.tb[0].tbs / 8);
    TESTASSERT(!source.empty());
    for (uint32_t i = 0; i < source.size(); ++i) {
      source[i] = (83 * i + ul.idx) & 0xff;
    }
    result.assign(source.size(), 0);
    srsran_pusch_data_nr_t uplink = {};
    uplink.payload[0]             = source.data();
    srsran_softbuffer_tx_reset(&encoder);
    pusch.grant.tb[0].softbuffer.tx = &encoder;
    TESTASSERT(srsran_ue_ul_nr_encode_pusch(&ue_ul, &ul, &pusch, &uplink) == SRSRAN_SUCCESS);
    srsran_ofdm_set_nr_slot(&gnb_ul.fft, ul.idx);
    TESTASSERT(srsran_gnb_ul_fft(&gnb_ul) == SRSRAN_SUCCESS);
    srsran_pusch_res_nr_t up = {};
    up.tb[0].payload         = result.data();
    srsran_softbuffer_rx_reset(&decoder);
    pusch.grant.tb[0].softbuffer.rx = &decoder;
    TESTASSERT(srsran_gnb_ul_get_pusch(&gnb_ul, &ul, &pusch, &pusch.grant, &up) == SRSRAN_SUCCESS);
    TESTASSERT(up.tb[0].crc && result == source);

    {
      worker->run(cfg, dl.idx, ul.idx, rx, downlink, source, samples.data());
      srsran_uci_cfg_nr_t uci_cfg = {};
      uci_cfg.ack.count           = 1;
      TESTASSERT(srsran_ra_ul_set_grant_uci_nr(&cfg.carrier, &cfg.pusch, &uci_cfg, &pusch) == SRSRAN_SUCCESS);
      srsran_softbuffer_rx_reset(&decoder);
      std::fill(result.begin(), result.end(), 0);
      up               = {};
      up.tb[0].payload = result.data();
      TESTASSERT(srsran_gnb_ul_fft(&gnb_ul) == SRSRAN_SUCCESS);
      TESTASSERT(srsran_gnb_ul_get_pusch(&gnb_ul, &ul, &pusch, &pusch.grant, &up) == SRSRAN_SUCCESS);
      TESTASSERT(up.tb[0].crc && result == source);
      TESTASSERT(up.uci.valid && up.uci.ack[0] == 1);
      printf("UE workers: DL slot %u, UL slot %u, PUSCH CRC OK, multiplexed ACK=1\n", dl.idx, ul.idx);
    }

    // Repeat the uplink opportunity without PUSCH to exercise standalone HARQ feedback.
    srsran_harq_ack_resource_t ack = {};
    TESTASSERT(cfg.get_pdsch_ack_resource(received_dl, ack) && ack.k1 == pusch.grant.k);
    const auto&          resource = cfg.pucch.sets[0].resources[0];
    srsran_uci_data_nr_t uci      = {};
    uci.cfg.ack.count             = 1;
    uci.value.ack[0]              = dl.idx % 2;
    TESTASSERT(srsran_ue_ul_nr_encode_pucch(&ue_ul, &ul, &cfg.pucch.common, &resource, &uci) == SRSRAN_SUCCESS);
    TESTASSERT(srsran_gnb_ul_fft(&gnb_ul) == SRSRAN_SUCCESS);
    srsran_uci_value_nr_t value = {};
    TESTASSERT(srsran_gnb_ul_get_pucch(&gnb_ul, &ul, &cfg.pucch.common, &resource, &uci.cfg, &value, nullptr) ==
               SRSRAN_SUCCESS);
    TESTASSERT(value.valid && value.ack[0] == uci.value.ack[0]);
    printf("BWP %u: SCS %s, %u PRB at CRB %u, slot %u, MCS %u, DL and UL DCI, PDSCH and PUSCH CRC OK, PUCCH ACK=%u\n",
           cfg.active_bwp_id,
           srsran_subcarrier_spacing_to_str(cfg.carrier.scs),
           cfg.carrier.nof_prb,
           cfg.carrier.start,
           index,
           mcs,
           value.ack[0]);
    return SRSRAN_SUCCESS;
  }

  int set_ue_carrier(const srsran_carrier_nr_t& carrier)
  {
    TESTASSERT(srsran_ue_dl_nr_set_carrier(&ue_dl, &carrier) == SRSRAN_SUCCESS);
    TESTASSERT(srsran_ue_ul_nr_set_carrier(&ue_ul, &carrier) == SRSRAN_SUCCESS);
    return SRSRAN_SUCCESS;
  }

  ~bwp_loopback()
  {
    worker.reset();
    srsran_softbuffer_tx_free(&encoder);
    srsran_softbuffer_rx_free(&decoder);
    srsran_gnb_dl_free(&gnb_dl);
    srsran_gnb_ul_free(&gnb_ul);
    srsran_ue_dl_nr_free(&ue_dl);
    srsran_ue_ul_nr_free(&ue_ul);
  }

  srsran_carrier_nr_t          initial = {};
  std::unique_ptr<worker_test> worker;

private:
  std::vector<cf_t>      samples;
  srsran_gnb_dl_t        gnb_dl  = {};
  srsran_gnb_ul_t        gnb_ul  = {};
  srsran_ue_dl_nr_t      ue_dl   = {};
  srsran_ue_ul_nr_t      ue_ul   = {};
  srsran_softbuffer_tx_t encoder = {};
  srsran_softbuffer_rx_t decoder = {};
};

} // namespace

int test_bwp_channels(const srsran::phy_cfg_nr_t& cfg, const srsran::phy_cfg_nr_t& initial)
{
  bwp_loopback radio;
  TESTASSERT(radio.init(cfg, initial) == SRSRAN_SUCCESS);
  const std::array<uint32_t, 4> mcs = {3, 11, 18, 22};
  for (uint32_t i = 0; i < mcs.size(); ++i) {
    uint32_t dl_slot = 8 + i;
    if (cfg.carrier.scs == srsran_subcarrier_spacing_15kHz) {
      dl_slot = 5 * i;
    } else if (cfg.carrier.scs == srsran_subcarrier_spacing_30kHz) {
      dl_slot = 4 + i % 2 + 10 * (i / 2);
    }
    TESTASSERT(radio.run(cfg, dl_slot, mcs[i]) == SRSRAN_SUCCESS);
  }
  radio.worker->restore(initial);
  TESTASSERT(radio.set_ue_carrier(radio.initial) == SRSRAN_SUCCESS);
  return SRSRAN_SUCCESS;
}
