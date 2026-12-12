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

#ifndef SRSUE_TDD_BWP_H
#define SRSUE_TDD_BWP_H

#include "srsran/adt/circular_map.h"
#include "srsran/asn1/rrc_nr.h"
#include "srsran/asn1/rrc_nr_utils.h"
#include "srsue/hdr/stack/rrc_nr/rrc_nr_config.h"
#include <map>
#include <memory>

namespace srsue {

/// Limit the advertised n78 channel widths to grids the UE can sample with its current RF configuration.
void fill_n78_capabilities(const rrc_nr_args_t&                               args,
                           const asn1::rrc_nr::serving_cell_cfg_common_sib_s& cell,
                           asn1::rrc_nr::band_nr_s&                           band,
                           asn1::rrc_nr::feature_sets_s&                      features);

/// Place dedicated CORESETs on the CRB grid and verify that monitored groups fit in the active BWP.
bool align_tdd_coresets(const srsran_carrier_nr_t& carrier, srsran_pdcch_cfg_nr_t& pdcch);

/// RRC resource indices are local to the selected BWP.
struct bwp_resources {
  srsran::static_circular_map<uint32_t, srsran_pucch_nr_resource_t, 128> pucch;
  std::map<uint32_t, srsran_csi_rs_zp_resource_t>                        zp;
  std::map<uint32_t, srsran_csi_rs_nzp_resource_t>                       nzp;
};

/// TS 38.331 ServingCellConfig. A TDD UE uses a paired DL and UL bandwidth part with the same identifier.
class tdd_bwp_config
{
public:
  /// Apply the RRC add, modify and release lists and select the common grid for the first active BWP.
  bool select(const asn1::rrc_nr::serving_cell_cfg_common_sib_s& cell,
              const asn1::rrc_nr::serving_cell_cfg_s&            dedicated,
              srsran::phy_cfg_nr_t&                              cfg,
              bwp_resources&                                     resources,
              bool&                                              configure_dedicated);

  void save_initial(const srsran::phy_cfg_nr_t& cfg, const bwp_resources& resources);
  bool restore_initial(srsran::phy_cfg_nr_t& cfg, bwp_resources& resources) const;

  const asn1::rrc_nr::bwp_dl_ded_s& downlink(uint32_t id) const { return dl.at(id).bwp_ded; }
  const asn1::rrc_nr::bwp_ul_ded_s& uplink(uint32_t id) const { return ul.at(id).bwp_ded; }

private:
  std::map<uint8_t, asn1::rrc_nr::bwp_dl_s> dl;
  std::map<uint8_t, asn1::rrc_nr::bwp_ul_s> ul;
  struct initial_bwp {
    srsran::phy_cfg_nr_t cfg;
    bwp_resources        resources;
  };
  std::shared_ptr<const initial_bwp> initial;
};

} // namespace srsue

#endif // SRSUE_TDD_BWP_H
