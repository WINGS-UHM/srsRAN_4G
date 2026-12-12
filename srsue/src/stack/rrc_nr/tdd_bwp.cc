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

#include "srsue/hdr/stack/rrc_nr/tdd_bwp.h"

#include "srsran/phy/phch/ra.h"

using namespace asn1::rrc_nr;
using namespace srsran;

namespace srsue {

// TS 38.306 channelBWs-DL and channelBWs-UL have the same bit order for FR1.
template <typename T>
static void set_channel_bandwidths(T& fr1, subcarrier_spacing_e scs, uint32_t mask)
{
  switch (scs.value) {
    case subcarrier_spacing_opts::khz15:
      fr1.scs_minus15k_hz_present = true;
      fr1.scs_minus15k_hz.from_number(mask);
      break;
    case subcarrier_spacing_opts::khz30:
      fr1.scs_minus30k_hz_present = true;
      fr1.scs_minus30k_hz.from_number(mask);
      break;
    case subcarrier_spacing_opts::khz60:
      fr1.scs_minus60k_hz_present = true;
      fr1.scs_minus60k_hz.from_number(mask);
      break;
    default:
      break;
  }
}

static void add_feature_set(band_nr_s& band, feature_sets_s& features, subcarrier_spacing_e scs, uint32_t width)
{
  feature_set_dl_per_cc_s dl;
  feature_set_ul_per_cc_s ul;
  // The Rel-15 SupportedBandwidth enumeration omits 70 and 90 MHz. Report the next ceiling and the exact channel bits.
  uint32_t ceiling = (width == 70 || width == 90) ? width + 10 : width;
  if (!asn1::number_to_enum(dl.supported_bw_dl.set_fr1(), ceiling)) {
    return;
  }
  ul.supported_bw_ul                 = dl.supported_bw_dl;
  dl.supported_subcarrier_spacing_dl = ul.supported_subcarrier_spacing_ul = scs;
  dl.ch_bw_minus90mhz_present = ul.ch_bw_minus90mhz_present = width >= 90;
  features.feature_sets_dl_per_cc.push_back(dl);
  features.feature_sets_ul_per_cc.push_back(ul);

  if (!band.ch_bws_dl_present) {
    band.ch_bws_dl_present = band.ch_bws_ul_present = true;
    band.ch_bws_dl.set_fr1();
    band.ch_bws_ul.set_fr1();
  }
  uint32_t mask = 0;
  for (uint32_t mhz : {5U, 10U, 15U, 20U, 25U, 30U, 40U, 50U, 60U, 80U}) {
    mask = (mask << 1U) | (mhz >= 10 && mhz <= width);
  }
  set_channel_bandwidths(band.ch_bws_dl.fr1(), scs, mask);
  set_channel_bandwidths(band.ch_bws_ul.fr1(), scs, mask);
  if (width >= 70) {
    if (!band.ch_bws_dl_v1590.is_present()) {
      band.ext = true;
      band.ch_bws_dl_v1590.set_present();
      band.ch_bws_ul_v1590.set_present();
      band.ch_bws_dl_v1590->set_fr1();
      band.ch_bws_ul_v1590->set_fr1();
    }
    set_channel_bandwidths(band.ch_bws_dl_v1590->fr1(), scs, 1U << 15U);
    set_channel_bandwidths(band.ch_bws_ul_v1590->fr1(), scs, 1U << 15U);
  }
}

void fill_n78_capabilities(const rrc_nr_args_t&                 args,
                           const serving_cell_cfg_common_sib_s& cell,
                           band_nr_s&                           band,
                           feature_sets_s&                      features)
{
  uint32_t width = srsran_fr1_bandwidth_mhz(args.nof_prb, args.scs);
  add_feature_set(band, features, cell.dl_cfg_common.init_dl_bwp.generic_params.subcarrier_spacing, width);

  // An additional numerology requires matching UL and DL grids at the same Point A and sample clock.
  for (const auto& carrier : cell.dl_cfg_common.freq_info_dl.scs_specific_carrier_list) {
    if (carrier.subcarrier_spacing != subcarrier_spacing_opts::khz60) {
      continue;
    }
    uint32_t extra_width = srsran_fr1_bandwidth_mhz(carrier.carrier_bw, srsran_subcarrier_spacing_60kHz);
    if (extra_width < 10 || extra_width > width || extra_width == 35 || extra_width == 45) {
      continue;
    }
    bwp_s bwp                = {};
    bwp.subcarrier_spacing   = carrier.subcarrier_spacing;
    bwp.location_and_bw      = srsran_ra_type2_to_riv(carrier.carrier_bw, 0, SRSRAN_MAX_PRB_NR);
    srsran_carrier_nr_t grid = {};
    if (make_phy_tdd_bwp(cell, bwp, bwp, &grid) && srsran_carrier_nr_set_srate(&grid, args.srate_hz)) {
      add_feature_set(band, features, bwp.subcarrier_spacing, extra_width);
    }
    break;
  }
}

bool align_tdd_coresets(const srsran_carrier_nr_t& carrier, srsran_pdcch_cfg_nr_t& pdcch)
{
  for (uint32_t i = 0; i < SRSRAN_UE_DL_NR_MAX_NOF_CORESET; ++i) {
    if (!pdcch.coreset_present[i]) {
      continue;
    }
    auto& coreset = pdcch.coreset[i];
    if (i != 0) {
      // TS 38.331 frequencyDomainResources starts at the first complete group of six common resource blocks.
      coreset.offset_rb = (6U - carrier.start % 6U) % 6U;
    }
    if (srsran_coreset_get_bw(&coreset) == 0) {
      return false;
    }
    for (uint32_t group = 0; group < SRSRAN_CORESET_FREQ_DOMAIN_RES_SIZE; ++group) {
      if (coreset.freq_resources[group] && coreset.offset_rb + (group + 1) * 6 > carrier.nof_prb) {
        return false;
      }
    }
  }
  for (uint32_t i = 0; i < SRSRAN_UE_DL_NR_MAX_NOF_SEARCH_SPACE; ++i) {
    if (pdcch.search_space_present[i]) {
      uint32_t id = pdcch.search_space[i].coreset_id;
      if (id >= SRSRAN_UE_DL_NR_MAX_NOF_CORESET || !pdcch.coreset_present[id]) {
        return false;
      }
    }
  }
  return true;
}

// Absence of a dedicated channel in an RRC modification keeps the previously configured channel.
static void update_dedicated(bwp_dl_ded_s& dst, const bwp_dl_ded_s& src)
{
  if (src.pdcch_cfg_present) {
    dst.pdcch_cfg_present = true;
    dst.pdcch_cfg         = src.pdcch_cfg;
  }
  if (src.pdsch_cfg_present) {
    dst.pdsch_cfg_present = true;
    dst.pdsch_cfg         = src.pdsch_cfg;
  }
}

static void update_dedicated(bwp_ul_ded_s& dst, const bwp_ul_ded_s& src)
{
  if (src.pucch_cfg_present) {
    dst.pucch_cfg_present = true;
    dst.pucch_cfg         = src.pucch_cfg;
  }
  if (src.pusch_cfg_present) {
    dst.pusch_cfg_present = true;
    dst.pusch_cfg         = src.pusch_cfg;
  }
}

// RRC may configure a BWP and select it in a subsequent message. Keep the common parameters on a dedicated-only update.
template <typename T, typename R>
static bool update_list(std::map<uint8_t, T>&     list,
                        const R&                  release,
                        const asn1::dyn_array<T>& add,
                        uint32_t                  active_id,
                        bool&                     changed)
{
  for (uint8_t id : release) {
    list.erase(id);
  }
  for (const auto& bwp : add) {
    if (bwp.bwp_id == 0 || bwp.bwp_id > 4) {
      return false;
    }
    changed |= bwp.bwp_id == active_id;
    auto& dst  = list[bwp.bwp_id];
    dst.bwp_id = bwp.bwp_id;
    if (bwp.bwp_common_present) {
      dst.bwp_common         = bwp.bwp_common;
      dst.bwp_common_present = true;
    }
    if (bwp.bwp_ded_present) {
      update_dedicated(dst.bwp_ded, bwp.bwp_ded);
      dst.bwp_ded_present = true;
    }
    if (!dst.bwp_common_present) {
      return false;
    }
  }
  return true;
}

static bool configure_common(const serving_cell_cfg_common_sib_s& cell,
                             const bwp_dl_common_s&               dl,
                             const bwp_ul_common_s&               ul,
                             phy_cfg_nr_t&                        cfg)
{
  if (!make_phy_tdd_bwp(cell, dl.generic_params, ul.generic_params, &cfg.carrier)) {
    return false;
  }

  // Channel resources are local to a BWP. Preserve the SSB, TDD pattern and cell-specific DMRS position.
  auto type_a_pos                    = cfg.pdsch.typeA_pos;
  cfg.pdcch                          = {};
  cfg.pdsch                          = {};
  cfg.pusch                          = {};
  cfg.pucch                          = {};
  cfg.csi                            = {};
  cfg.prach                          = {};
  cfg.prach_nr_tdd                   = false;
  cfg.harq_ack.nof_dl_data_to_ul_ack = 0;
  cfg.pdsch.typeA_pos                = type_a_pos;
  cfg.pdsch.scs_cfg                  = cfg.carrier.scs;
  cfg.pusch.scs_cfg                  = cfg.carrier.scs;
  if (dl.pdcch_cfg_common_present && dl.pdcch_cfg_common.is_setup() &&
      !fill_phy_pdcch_cfg_common(dl.pdcch_cfg_common.setup(), &cfg.pdcch)) {
    return false;
  }
  if (dl.pdsch_cfg_common_present && dl.pdsch_cfg_common.is_setup() &&
      !fill_phy_pdsch_cfg_common(dl.pdsch_cfg_common.setup(), &cfg.pdsch)) {
    return false;
  }
  if (ul.pusch_cfg_common_present && ul.pusch_cfg_common.is_setup() &&
      !fill_phy_pusch_cfg_common(ul.pusch_cfg_common.setup(), &cfg.pusch)) {
    return false;
  }
  if (ul.pucch_cfg_common_present && ul.pucch_cfg_common.is_setup()) {
    fill_phy_pucch_cfg_common(ul.pucch_cfg_common.setup(), &cfg.pucch.common);
  }
  return true;
}

void tdd_bwp_config::save_initial(const phy_cfg_nr_t& cfg, const bwp_resources& resources)
{
  initial = std::make_shared<initial_bwp>(initial_bwp{cfg, resources});
}

bool tdd_bwp_config::restore_initial(phy_cfg_nr_t& cfg, bwp_resources& resources) const
{
  if (!initial) {
    return false;
  }
  cfg       = initial->cfg;
  resources = bwp_resources(initial->resources);
  return true;
}

bool tdd_bwp_config::select(const serving_cell_cfg_common_sib_s& cell,
                            const serving_cell_cfg_s&            dedicated,
                            phy_cfg_nr_t&                        cfg,
                            bwp_resources&                       resources,
                            bool&                                configure_dedicated)
{
  const auto& uplink_cfg = dedicated.ul_cfg;
  uint32_t    dl_id = dedicated.first_active_dl_bwp_id_present ? dedicated.first_active_dl_bwp_id : cfg.active_bwp_id;
  uint32_t    ul_id = dedicated.ul_cfg_present && uplink_cfg.first_active_ul_bwp_id_present
                          ? uplink_cfg.first_active_ul_bwp_id
                          : cfg.active_bwp_id;
  if (dl_id != ul_id) {
    return false;
  }

  // Stage the changes so a rejected configuration leaves both the active grid and stored BWPs intact.
  bool changed = dl_id != cfg.active_bwp_id;
  auto next_dl = dl;
  auto next_ul = ul;
  if (!update_list(next_dl, dedicated.dl_bwp_to_release_list, dedicated.dl_bwp_to_add_mod_list, dl_id, changed) ||
      (dedicated.ul_cfg_present &&
       !update_list(next_ul, uplink_cfg.ul_bwp_to_release_list, uplink_cfg.ul_bwp_to_add_mod_list, ul_id, changed))) {
    return false;
  }

  configure_dedicated = dl_id != 0 && changed;
  if (dl_id != 0) {
    auto down = next_dl.find(dl_id);
    auto up   = next_ul.find(ul_id);
    if (down == next_dl.end() || up == next_ul.end() || !down->second.bwp_ded_present || !up->second.bwp_ded_present) {
      return false;
    }
    if (changed) {
      phy_cfg_nr_t next_cfg = cfg;
      if (!configure_common(cell, down->second.bwp_common, up->second.bwp_common, next_cfg)) {
        return false;
      }
      if (cfg.active_bwp_id == 0) {
        save_initial(cfg, resources);
      } else if (cfg.active_bwp_id == dl_id && cfg.carrier_is_equal(next_cfg)) {
        // A channel modification on the same grid does not release the cell's CSI measurement configuration.
        next_cfg.csi = cfg.csi;
        std::copy_n(cfg.pdsch.nzp_csi_rs_sets, SRSRAN_PHCH_CFG_MAX_NOF_CSI_RS_SETS, next_cfg.pdsch.nzp_csi_rs_sets);
      }
      if (cfg.active_bwp_id != dl_id || !cfg.carrier_is_equal(next_cfg)) {
        resources.nzp.clear();
      }
      resources.pucch.clear();
      resources.zp.clear();
      cfg = next_cfg;
    }
  } else if (cfg.active_bwp_id != 0) {
    if (!restore_initial(cfg, resources)) {
      return false;
    }
    initial.reset();
  }

  dl                  = std::move(next_dl);
  ul                  = std::move(next_ul);
  cfg.active_bwp_id   = dl_id;
  cfg.nof_dl_bwp      = dl.size();
  cfg.nof_ul_bwp      = ul.size();
  cfg.initial_bwp_prb = initial ? initial->cfg.carrier.nof_prb : cfg.carrier.nof_prb;
  return true;
}

} // namespace srsue
