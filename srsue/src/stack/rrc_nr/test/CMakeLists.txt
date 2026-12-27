# SPDX-FileCopyrightText: Copyright (C) 2013-2026 Software Radio Systems Limited
# SPDX-License-Identifier: AGPL-3.0-or-later

add_executable(ue_rrc_nr_test ue_rrc_nr_test.cc tdd_bwp_phy_test.cc)
target_link_libraries(ue_rrc_nr_test srsue_rrc srsue_rrc_nr srsue_upper srsue_phy srsran_radio srsran_common srsran_pdcp srsran_phy rrc_asn1 rrc_nr_asn1)
add_nr_test(ue_rrc_nr_test ue_rrc_nr_test)
add_nr_test(ue_rrc_nr_tdd_bwp ue_rrc_nr_test --tdd-bwp)
add_nr_advanced_test(ue_rrc_nr_tdd_grids ue_rrc_nr_test --tdd-grids)
add_nr_test(ue_rrc_nr_n257 ue_rrc_nr_test --n257)
