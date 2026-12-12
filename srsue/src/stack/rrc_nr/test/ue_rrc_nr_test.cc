// SPDX-FileCopyrightText: Copyright (C) 2013-2026 Software Radio Systems Limited
// SPDX-License-Identifier: AGPL-3.0-or-later

#include "srsran/common/test_common.h"
#include "srsran/interfaces/ue_gw_interfaces.h"
#include "srsran/interfaces/ue_interfaces.h"
#include "srsran/interfaces/ue_pdcp_interfaces.h"
#include "srsran/interfaces/ue_rlc_interfaces.h"
#include "srsran/interfaces/ue_usim_interfaces.h"
#include "srsran/phy/phch/ra.h"
#include "srsue/hdr/stack/rrc/rrc.h"
#include "srsue/hdr/stack/rrc_nr/rrc_nr.h"
#include <algorithm>
#include <iterator>

using namespace srsue;

int test_bwp_channels(const srsran::phy_cfg_nr_t& cfg, const srsran::phy_cfg_nr_t& initial);

class dummy_phy : public phy_interface_rrc_nr
{
public:
  srsran::phy_cfg_nr_t current            = {};
  unsigned             changes            = 0;
  double               srate_hz           = 0;
  double               search_ssb_hz      = 0;
  bool                 simulate_cell      = false;
  bool                 fail_on_completion = false;

  bool set_config(const srsran::phy_cfg_nr_t& cfg) override
  {
    auto next = cfg;
    if (srate_hz && !srsran_carrier_nr_set_srate(&next.carrier, srate_hz)) {
      return false;
    }
    if (fail_on_completion) {
      return true;
    }
    current = next;
    ++changes;
    return true;
  }

private:
  phy_nr_state_t get_state() override { return PHY_NR_STATE_IDLE; };
  void           reset_nr() override{};
  bool           start_cell_search(const cell_search_args_t& req) override
  {
    search_ssb_hz = req.ssb_freq_hz;
    return simulate_cell;
  }
  bool           start_cell_select(const cell_select_args_t& req) override { return simulate_cell; };
};

class dummy_mac : public mac_interface_rrc_nr
{
  void reset() {}
  int  setup_lcid(const srsran::logical_channel_config_t& config) { return SRSRAN_SUCCESS; }
  int  set_config(const srsran::bsr_cfg_nr_t& bsr_cfg) { return SRSRAN_SUCCESS; }
  int  set_config(const srsran::sr_cfg_nr_t& sr_cfg) { return SRSRAN_SUCCESS; }
  int  set_config(const srsran::dl_harq_cfg_nr_t& dl_hrq_cfg) { return SRSRAN_SUCCESS; }
  void set_config(const srsran::rach_cfg_nr_t& rach_cfg) {}
  int  add_tag_config(const srsran::tag_cfg_nr_t& tag_cfg) { return SRSRAN_SUCCESS; }
  int  set_config(const srsran::phr_cfg_nr_t& phr_cfg) { return SRSRAN_SUCCESS; }
  int  remove_tag_config(const uint32_t tag_id) { return SRSRAN_SUCCESS; }
  void bcch_search(bool) {}

  void start_ra_procedure() {}

  void set_contention_id(const uint64_t ue_identity){};

  bool set_crnti(const uint16_t crnti) { return true; };
};

class dummy_rlc : public rlc_interface_rrc
{
  void reset() {}
  void reestablish() {}
  void reestablish(uint32_t lcid) {}
  int  add_bearer(uint32_t lcid, const srsran::rlc_config_t& cnfg) { return SRSRAN_SUCCESS; }
  int  add_bearer_mrb(uint32_t lcid) { return SRSRAN_SUCCESS; }
  void del_bearer(uint32_t lcid) {}
  void suspend_bearer(uint32_t lcid) {}
  void resume_bearer(uint32_t lcid) {}
  void change_lcid(uint32_t old_lcid, uint32_t new_lcid) {}
  bool has_bearer(uint32_t lcid) { return true; }
  bool has_data(const uint32_t lcid) { return true; }
  bool is_suspended(const uint32_t lcid) { return true; }
  void write_sdu(uint32_t lcid, srsran::unique_byte_buffer_t sdu)
  {
    last_lcid = lcid;
    last_sdu  = std::move(sdu);
  }

public:
  uint32_t                     last_lcid = 99;
  srsran::unique_byte_buffer_t last_sdu;
};

class dummy_pdcp : public pdcp_interface_rrc
{
public:
  srsran::unique_byte_buffer_t last_sdu;

private:
  void set_enabled(uint32_t lcid, bool enabled){};
  void reestablish(){};
  void reestablish(uint32_t lcid){};
  void reset(){};
  void write_sdu(uint32_t lcid, srsran::unique_byte_buffer_t sdu, int sn = -1) override { last_sdu = std::move(sdu); }
  int  add_bearer(uint32_t lcid, const srsran::pdcp_config_t& cnfg) { return SRSRAN_SUCCESS; };
  void del_bearer(uint32_t lcid){};
  void change_lcid(uint32_t old_lcid, uint32_t new_lcid){};
  void config_security(uint32_t lcid, const srsran::as_security_config_t& sec_cfg){};
  void config_security_all(const srsran::as_security_config_t& sec_cfg){};
  void enable_integrity(uint32_t lcid, srsran::srsran_direction_t direction){};
  void enable_encryption(uint32_t                   lcid,
                         srsran::srsran_direction_t direction = srsran::srsran_direction_t::DIRECTION_TXRX){};
  void send_status_report(){};
  void send_status_report(uint32_t lcid){};
};

class dummy_sdap : public sdap_interface_pdcp_nr, public sdap_interface_gw_nr, public sdap_interface_rrc
{
  void write_pdu(uint32_t lcid, srsran::unique_byte_buffer_t pdu) final{};
  void write_sdu(uint32_t lcid, srsran::unique_byte_buffer_t pdu) final{};
  bool set_bearer_cfg(uint32_t lcid, const sdap_interface_rrc::bearer_cfg_t& cfg) final { return true; };
};

class dummy_gw : public gw_interface_rrc
{
  void add_mch_port(uint32_t lcid, uint32_t port){};
  bool is_running() { return true; };
};

class dummy_eutra : public rrc_eutra_interface_rrc_nr
{
  void new_cell_meas_nr(const std::vector<phy_meas_nr_t>& meas){};
  void nr_rrc_con_reconfig_complete(bool status){};
  void nr_notify_reconfiguration_failure(){};
  void nr_scg_failure_information(const srsran::scg_failure_cause_t cause){};
};

class dummy_nas : public nas_5g_interface_rrc_nr
{
  int      write_pdu(srsran::unique_byte_buffer_t pdu) { return SRSRAN_SUCCESS; };
  int      get_k_amf(srsran::as_key_t& k_amf) { return SRSRAN_SUCCESS; };
  uint32_t get_ul_nas_count() { return SRSRAN_SUCCESS; };
};

class dummy_sim : public usim_interface_rrc_nr
{
  void generate_nr_as_keys(srsran::as_key_t& k_amf, uint32_t count_ul, srsran::as_security_config_t* sec_cfg){};
  bool generate_nr_context(uint16_t sk_counter, srsran::as_security_config_t* sec_cfg) { return true; }
  bool update_nr_context(srsran::as_security_config_t* sec_cfg) { return true; }
};

class dummy_stack : public stack_interface_rrc
{
  srsran::tti_point get_current_tti() final { return srsran::tti_point(); };
  void              add_eps_bearer(uint8_t eps_bearer_id, srsran::srsran_rat_t rat, uint32_t lcid) final{};
  void              remove_eps_bearer(uint8_t eps_bearer_id) final{};
  void              reset_eps_bearers() final{};
};

int rrc_nr_cap_request_test()
{
  srslog::basic_logger& logger = srslog::fetch_basic_logger("RRC-NR");
  logger.set_level(srslog::basic_levels::debug);
  logger.set_hex_dump_max_size(-1);
  srsran::task_scheduler    task_sched{512, 100};
  srsran::task_sched_handle task_sched_handle(&task_sched);
  srsue::rrc_nr             rrc_nr(task_sched_handle);
  srsran::byte_buffer_t     caps;

  dummy_phy     dummy_phy;
  dummy_mac     dummy_mac;
  dummy_rlc     dummy_rlc;
  dummy_pdcp    dummy_pdcp;
  dummy_sdap    dummy_sdap;
  dummy_gw      dummy_gw;
  dummy_nas     dummy_nas;
  dummy_eutra   dummy_eutra;
  dummy_sim     dummy_sim;
  dummy_stack   dummy_stack;
  rrc_nr_args_t rrc_nr_args = {};

  rrc_nr_args.supported_bands_eutra.push_back(7);
  rrc_nr_args.supported_bands_nr.push_back(78);

  TESTASSERT(rrc_nr.init(&dummy_phy,
                         &dummy_mac,
                         &dummy_rlc,
                         &dummy_pdcp,
                         &dummy_sdap,
                         &dummy_gw,
                         &dummy_nas,
                         &dummy_eutra,
                         &dummy_sim,
                         task_sched.get_timer_handler(),
                         &dummy_stack,
                         rrc_nr_args) == SRSRAN_SUCCESS);

  TESTASSERT(rrc_nr.get_eutra_nr_capabilities(&caps) == SRSRAN_SUCCESS);
  TESTASSERT(rrc_nr.get_nr_capabilities(&caps) == SRSRAN_SUCCESS);
  return SRSRAN_SUCCESS;
}

int rrc_nsa_reconfig_tdd_test()
{
  srslog::basic_logger& logger = srslog::fetch_basic_logger("RRC-NR");
  logger.set_level(srslog::basic_levels::debug);
  logger.set_hex_dump_max_size(-1);
  srsran::task_scheduler    task_sched{512, 100};
  srsran::task_sched_handle task_sched_handle(&task_sched);
  srsue::rrc_nr             rrc_nr(task_sched_handle);

  dummy_phy     dummy_phy;
  dummy_mac     dummy_mac;
  dummy_rlc     dummy_rlc;
  dummy_pdcp    dummy_pdcp;
  dummy_sdap    dummy_sdap;
  dummy_gw      dummy_gw;
  dummy_nas     dummy_nas;
  dummy_eutra   dummy_eutra;
  dummy_sim     dummy_sim;
  dummy_stack   dummy_stack;
  rrc_nr_args_t rrc_nr_args = {};
  TESTASSERT(rrc_nr.init(&dummy_phy,
                         &dummy_mac,
                         &dummy_rlc,
                         &dummy_pdcp,
                         &dummy_sdap,
                         &dummy_gw,
                         &dummy_nas,
                         &dummy_eutra,
                         &dummy_sim,
                         task_sched.get_timer_handler(),
                         &dummy_stack,
                         rrc_nr_args) == SRSRAN_SUCCESS);

  uint8_t msg[] = {
      0x20, 0x12, 0xaa, 0x00, 0x02, 0x00, 0x80, 0x23, 0x00, 0x01, 0xfb, 0x54, 0x94, 0x10, 0x43, 0xc6, 0x40, 0x62, 0x04,
      0x40, 0x60, 0xae, 0x20, 0x58, 0xe0, 0x3e, 0xa4, 0x1d, 0x02, 0x60, 0x19, 0x00, 0x82, 0x28, 0x01, 0x64, 0x29, 0xdc,
      0x6f, 0xa3, 0x49, 0xad, 0x40, 0x02, 0x69, 0x35, 0x89, 0x00, 0x00, 0x00, 0x66, 0xc6, 0xd9, 0x22, 0x51, 0x00, 0xff,
      0x80, 0x00, 0x00, 0x00, 0x00, 0x8d, 0xc1, 0x10, 0x80, 0x01, 0x24, 0x42, 0x00, 0x68, 0x0a, 0x36, 0x00, 0x9a, 0x4d,
      0x62, 0x40, 0x00, 0x00, 0x19, 0xb8, 0xdb, 0x24, 0x48, 0x01, 0x00, 0x04, 0x17, 0x12, 0x8c, 0x78, 0x01, 0x25, 0x18,
      0x83, 0x70, 0xc6, 0xe3, 0xa2, 0x47, 0x01, 0x80, 0x22, 0x07, 0x03, 0x00, 0x10, 0x1e, 0x23, 0x00, 0xd2, 0x4b, 0x81,
      0xb5, 0x00, 0x02, 0xff, 0x00, 0x00, 0x00, 0x00, 0x01, 0x06, 0xe1, 0x10, 0x40, 0x00, 0x92, 0x22, 0x4a, 0x00, 0x00,
      0x90, 0x40, 0x00, 0x04, 0x0d, 0x3a, 0x00, 0x08, 0x02, 0x91, 0x8a, 0x92, 0x42, 0x0e, 0x00, 0x00, 0x00, 0x00, 0x00,
      0x00, 0x00, 0x4e, 0x04, 0x08, 0x10, 0x20, 0x40, 0x81, 0x02, 0x08, 0x00, 0x00, 0x21, 0x40, 0x00, 0x23, 0x34, 0x1c,
      0x01, 0x0c, 0xc8, 0x50, 0x09, 0x08, 0x60, 0x51, 0x00, 0xab, 0x2a, 0x22, 0x24, 0x40, 0x02, 0x90, 0x5f, 0xfd, 0x29,
      0x49, 0x8c, 0x63, 0x62, 0x45, 0x6a, 0x00, 0x00, 0x01, 0x80, 0x0c, 0x00, 0x04, 0x10, 0x00, 0x71, 0x00, 0x04, 0x80,
      0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x04, 0x8a, 0x04, 0x94, 0x0b, 0xc3, 0xe0, 0x06, 0x80, 0x40, 0x00};

  asn1::cbit_ref           bref(msg, sizeof(msg));
  asn1::rrc::dl_dcch_msg_s dl_dcch_msg;

  TESTASSERT(dl_dcch_msg.unpack(bref) == asn1::SRSASN_SUCCESS);
  TESTASSERT(dl_dcch_msg.msg.type().value == dl_dcch_msg_type_c::types_opts::c1);

  dl_dcch_msg_type_c::c1_c_* c1       = &dl_dcch_msg.msg.c1();
  rrc_conn_recfg_r8_ies_s    rx_recfg = c1->rrc_conn_recfg().crit_exts.c1().rrc_conn_recfg_r8();

  const asn1::rrc::rrc_conn_recfg_v1510_ies_s rrc_conn_recfg_v1510_ies =
      rx_recfg.non_crit_ext.non_crit_ext.non_crit_ext.non_crit_ext.non_crit_ext.non_crit_ext.non_crit_ext.non_crit_ext;

  bool endc_release_and_add_r15 = false;

  asn1::rrc_nr::rrc_recfg_s rrc_nr_reconf = {};
  rrc_nr_reconf.crit_exts.set_rrc_recfg();

  TESTASSERT(rrc_conn_recfg_v1510_ies.nr_cfg_r15.type() == setup_opts::options::setup);

  endc_release_and_add_r15 = rrc_conn_recfg_v1510_ies.nr_cfg_r15.setup().endc_release_and_add_r15;

  TESTASSERT(rrc_conn_recfg_v1510_ies.nr_cfg_r15.setup().nr_secondary_cell_group_cfg_r15_present);

  asn1::cbit_ref bref0(rrc_conn_recfg_v1510_ies.nr_cfg_r15.setup().nr_secondary_cell_group_cfg_r15.data(),
                       rrc_conn_recfg_v1510_ies.nr_cfg_r15.setup().nr_secondary_cell_group_cfg_r15.size());

  asn1::rrc_nr::rrc_recfg_s secondary_cell_group_r15;
  TESTASSERT(secondary_cell_group_r15.unpack(bref0) == asn1::SRSASN_SUCCESS);
  TESTASSERT(secondary_cell_group_r15.crit_exts.rrc_recfg().secondary_cell_group.size() > 0);

  rrc_nr_reconf.crit_exts.rrc_recfg().secondary_cell_group =
      secondary_cell_group_r15.crit_exts.rrc_recfg().secondary_cell_group;

  TESTASSERT(rrc_conn_recfg_v1510_ies.sk_counter_r15_present);
  rrc_nr_reconf.crit_exts.rrc_recfg().non_crit_ext_present                                      = true;
  rrc_nr_reconf.crit_exts.rrc_recfg().non_crit_ext.non_crit_ext_present                         = true;
  rrc_nr_reconf.crit_exts.rrc_recfg().non_crit_ext.non_crit_ext.non_crit_ext_present            = true;
  rrc_nr_reconf.crit_exts.rrc_recfg().non_crit_ext.non_crit_ext.non_crit_ext.sk_counter_present = true;
  rrc_nr_reconf.crit_exts.rrc_recfg().non_crit_ext.non_crit_ext.non_crit_ext.sk_counter =
      rrc_conn_recfg_v1510_ies.sk_counter_r15;

  TESTASSERT(rrc_conn_recfg_v1510_ies.nr_radio_bearer_cfg1_r15_present);
  rrc_nr_reconf.crit_exts.rrc_recfg().radio_bearer_cfg_present = true;
  asn1::rrc_nr::radio_bearer_cfg_s radio_bearer_conf           = {};
  asn1::cbit_ref                   bref2(rrc_conn_recfg_v1510_ies.nr_radio_bearer_cfg1_r15.data(),
                       rrc_conn_recfg_v1510_ies.nr_radio_bearer_cfg1_r15.size());
  TESTASSERT(radio_bearer_conf.unpack(bref2) == asn1::SRSASN_SUCCESS);

  rrc_nr_reconf.crit_exts.rrc_recfg().radio_bearer_cfg = radio_bearer_conf;

  rrc_nr.rrc_reconfiguration(endc_release_and_add_r15, rrc_nr_reconf);

  task_sched.run_pending_tasks();
  return SRSRAN_SUCCESS;
}

int rrc_nsa_reconfig_fdd_test()
{
  srslog::basic_logger& logger = srslog::fetch_basic_logger("RRC-NR");
  logger.set_level(srslog::basic_levels::debug);
  logger.set_hex_dump_max_size(-1);
  srsran::task_scheduler    task_sched{512, 100};
  srsran::task_sched_handle task_sched_handle(&task_sched);
  srsue::rrc_nr             rrc_nr(task_sched_handle);

  dummy_phy     dummy_phy;
  dummy_mac     dummy_mac;
  dummy_rlc     dummy_rlc;
  dummy_pdcp    dummy_pdcp;
  dummy_sdap    dummy_sdap;
  dummy_gw      dummy_gw;
  dummy_nas     dummy_nas;
  dummy_eutra   dummy_eutra;
  dummy_sim     dummy_sim;
  dummy_stack   dummy_stack;
  rrc_nr_args_t rrc_nr_args = {};
  TESTASSERT(rrc_nr.init(&dummy_phy,
                         &dummy_mac,
                         &dummy_rlc,
                         &dummy_pdcp,
                         &dummy_sdap,
                         &dummy_gw,
                         &dummy_nas,
                         &dummy_eutra,
                         &dummy_sim,
                         task_sched.get_timer_handler(),
                         &dummy_stack,
                         rrc_nr_args) == SRSRAN_SUCCESS);

  uint8_t msg[] = {
      0x20, 0x12, 0xaa, 0x00, 0x02, 0x00, 0x80, 0x23, 0x00, 0x01, 0xfb, 0x54, 0x94, 0x10, 0x43, 0xc6, 0x40, 0x62, 0x04,
      0x40, 0x60, 0xae, 0x20, 0x58, 0xe0, 0x3e, 0xa4, 0x1d, 0x02, 0x60, 0x19, 0x00, 0x82, 0x28, 0x01, 0x64, 0x29, 0xdc,
      0x6f, 0xa3, 0x49, 0xad, 0x40, 0x02, 0x69, 0x35, 0x89, 0x00, 0x00, 0x00, 0x66, 0xc6, 0xd9, 0x22, 0x51, 0x00, 0xff,
      0x80, 0x00, 0x00, 0x00, 0x00, 0x8d, 0xc1, 0x10, 0x80, 0x01, 0x24, 0x42, 0x00, 0x68, 0x0a, 0x36, 0x00, 0x9a, 0x4d,
      0x62, 0x40, 0x00, 0x00, 0x19, 0xb8, 0xdb, 0x24, 0x48, 0x01, 0x00, 0x04, 0x17, 0x12, 0x8c, 0x78, 0x01, 0x25, 0x18,
      0x83, 0x70, 0xc6, 0xe3, 0xa2, 0x47, 0x01, 0x80, 0x22, 0x07, 0x03, 0x00, 0x10, 0x1e, 0x23, 0x00, 0xd2, 0x4b, 0x81,
      0xb5, 0x00, 0x02, 0xff, 0x00, 0x00, 0x00, 0x00, 0x01, 0x06, 0xe1, 0x10, 0x40, 0x00, 0x92, 0x22, 0x4a, 0x00, 0x00,
      0x90, 0x40, 0x00, 0x04, 0x0d, 0x3a, 0x00, 0x08, 0x02, 0x91, 0x8a, 0x92, 0x42, 0x0e, 0x00, 0x00, 0x00, 0x00, 0x00,
      0x00, 0x00, 0x4e, 0x04, 0x08, 0x10, 0x20, 0x40, 0x81, 0x02, 0x08, 0x00, 0x00, 0x21, 0x40, 0x00, 0x23, 0x34, 0x1c,
      0x01, 0x0c, 0xc8, 0x50, 0x09, 0x08, 0x60, 0x51, 0x00, 0xab, 0x2a, 0x22, 0x24, 0x40, 0x02, 0x90, 0x5f, 0xfd, 0x29,
      0x49, 0x8c, 0x63, 0x62, 0x45, 0x6a, 0x00, 0x00, 0x01, 0x80, 0x0c, 0x00, 0x04, 0x10, 0x00, 0x71, 0x00, 0x04, 0x80,
      0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x04, 0x8a, 0x04, 0x94, 0x0b, 0xc3, 0xe0, 0x06, 0x80, 0x40, 0x00};

  asn1::cbit_ref           bref(msg, sizeof(msg));
  asn1::rrc::dl_dcch_msg_s dl_dcch_msg;

  TESTASSERT(dl_dcch_msg.unpack(bref) == asn1::SRSASN_SUCCESS);
  TESTASSERT(dl_dcch_msg.msg.type().value == dl_dcch_msg_type_c::types_opts::c1);

  dl_dcch_msg_type_c::c1_c_* c1       = &dl_dcch_msg.msg.c1();
  rrc_conn_recfg_r8_ies_s    rx_recfg = c1->rrc_conn_recfg().crit_exts.c1().rrc_conn_recfg_r8();

  const asn1::rrc::rrc_conn_recfg_v1510_ies_s rrc_conn_recfg_v1510_ies =
      rx_recfg.non_crit_ext.non_crit_ext.non_crit_ext.non_crit_ext.non_crit_ext.non_crit_ext.non_crit_ext.non_crit_ext;

  bool endc_release_and_add_r15 = false;

  asn1::rrc_nr::rrc_recfg_s rrc_nr_reconf = {};
  rrc_nr_reconf.crit_exts.set_rrc_recfg();

  TESTASSERT(rrc_conn_recfg_v1510_ies.nr_cfg_r15.type() == setup_opts::options::setup);

  endc_release_and_add_r15 = rrc_conn_recfg_v1510_ies.nr_cfg_r15.setup().endc_release_and_add_r15;

  TESTASSERT(rrc_conn_recfg_v1510_ies.nr_cfg_r15.setup().nr_secondary_cell_group_cfg_r15_present);

  asn1::cbit_ref bref0(rrc_conn_recfg_v1510_ies.nr_cfg_r15.setup().nr_secondary_cell_group_cfg_r15.data(),
                       rrc_conn_recfg_v1510_ies.nr_cfg_r15.setup().nr_secondary_cell_group_cfg_r15.size());

  asn1::rrc_nr::rrc_recfg_s secondary_cell_group_r15;
  TESTASSERT(secondary_cell_group_r15.unpack(bref0) == asn1::SRSASN_SUCCESS);
  TESTASSERT(secondary_cell_group_r15.crit_exts.rrc_recfg().secondary_cell_group.size() > 0);

  rrc_nr_reconf.crit_exts.rrc_recfg().secondary_cell_group =
      secondary_cell_group_r15.crit_exts.rrc_recfg().secondary_cell_group;

  TESTASSERT(rrc_conn_recfg_v1510_ies.sk_counter_r15_present);
  rrc_nr_reconf.crit_exts.rrc_recfg().non_crit_ext_present                                      = true;
  rrc_nr_reconf.crit_exts.rrc_recfg().non_crit_ext.non_crit_ext_present                         = true;
  rrc_nr_reconf.crit_exts.rrc_recfg().non_crit_ext.non_crit_ext.non_crit_ext_present            = true;
  rrc_nr_reconf.crit_exts.rrc_recfg().non_crit_ext.non_crit_ext.non_crit_ext.sk_counter_present = true;
  rrc_nr_reconf.crit_exts.rrc_recfg().non_crit_ext.non_crit_ext.non_crit_ext.sk_counter =
      rrc_conn_recfg_v1510_ies.sk_counter_r15;

  TESTASSERT(rrc_conn_recfg_v1510_ies.nr_radio_bearer_cfg1_r15_present);
  rrc_nr_reconf.crit_exts.rrc_recfg().radio_bearer_cfg_present = true;
  asn1::rrc_nr::radio_bearer_cfg_s radio_bearer_conf           = {};
  asn1::cbit_ref                   bref2(rrc_conn_recfg_v1510_ies.nr_radio_bearer_cfg1_r15.data(),
                       rrc_conn_recfg_v1510_ies.nr_radio_bearer_cfg1_r15.size());
  TESTASSERT(radio_bearer_conf.unpack(bref2) == asn1::SRSASN_SUCCESS);

  rrc_nr_reconf.crit_exts.rrc_recfg().radio_bearer_cfg = radio_bearer_conf;

  rrc_nr.rrc_reconfiguration(endc_release_and_add_r15, rrc_nr_reconf);

  task_sched.run_pending_tasks();
  return SRSRAN_SUCCESS;
}

static asn1::dyn_octstring n78_sib1()
{
  asn1::dyn_octstring sib;
  sib.from_string(
      "748101701040040200000e000cd80018056109a00c200046402051320c6b6c61b3704020000100800041a235241213042693692c"
      "0000464e35b63224f80b0664abff0124e9106e28dc61b8e372c6fbf56c70ea008580d003058b6822800000000000000000");
  return sib;
}

static int select_tdd_cell(srsue::rrc_nr&       ue,
                           dummy_phy&           phy,
                           const rrc_nr_args_t& args,
                           uint32_t             coreset0_idx,
                           bool                 mapped_ssb = false)
{
  phy.simulate_cell = true;
  phy.srate_hz      = args.srate_hz;
  TESTASSERT(ue.connection_request(srsran::nr_establishment_cause_t::mt_Access, nullptr) == SRSRAN_SUCCESS);
  rrc_interface_phy_nr::cell_search_result_t found = {};
  found.cell_found                                 = true;
  found.pci                                        = 1;
  found.ssb_arfcn                                  = args.ssb_nr_arfcn;
  srsran_mib_nr_t mib                              = {};
  mib.scs_common                                   = args.scs;
  mib.dmrs_typeA_pos                               = srsran_dmrs_sch_typeA_pos_2;
  mib.coreset0_idx                                 = coreset0_idx;
  mib.ssb_offset                                   = mapped_ssb ? 2 : 0;
  TESTASSERT(srsran_pbch_msg_nr_mib_pack(&mib, &found.pbch_msg) == SRSRAN_SUCCESS);
  if (mapped_ssb) {
    // The MIB signals k_SSB=2 for a carrier one 120 kHz subcarrier below the advertised GSCN.
    TESTASSERT(phy.search_ssb_hz == 27999.84e6);
    ue.cell_search_found_cell(found);
    TESTASSERT(phy.changes == 0 && phy.search_ssb_hz == 27999.96e6);
    found.ssb_arfcn = 2079165;
  }
  ue.cell_search_found_cell(found);
  TESTASSERT(phy.changes == 1 && phy.current.pdcch.coreset_present[0] && phy.current.carrier.pci == found.pci);
  TESTASSERT(!phy.current.apply_t_offset);
  TESTASSERT(srsran_coreset_get_bw(&phy.current.pdcch.coreset[0]) ==
             (args.scs == srsran_subcarrier_spacing_15kHz ? 48U : 24U));
  ue.set_phy_config_complete(true);
  rrc_interface_phy_nr::cell_select_result_t selected = {};
  selected.status                                     = rrc_interface_phy_nr::cell_select_result_t::SUCCESSFUL;
  ue.cell_select_completed(selected);
  phy.changes = 0;
  return SRSRAN_SUCCESS;
}

int rrc_nr_setup_request_test()
{
  srslog::basic_logger& logger = srslog::fetch_basic_logger("RRC-NR");
  logger.set_level(srslog::basic_levels::debug);
  logger.set_hex_dump_max_size(-1);
  srsran::task_scheduler    task_sched{512, 100};
  srsran::task_sched_handle task_sched_handle(&task_sched);
  srsue::rrc_nr             rrc_nr(task_sched_handle);
  srsran::byte_buffer_t     caps;

  dummy_phy     dummy_phy;
  dummy_mac     dummy_mac;
  dummy_rlc     dummy_rlc;
  dummy_pdcp    dummy_pdcp;
  dummy_sdap    dummy_sdap;
  dummy_gw      dummy_gw;
  dummy_nas     dummy_nas;
  dummy_sim     dummy_sim;
  dummy_stack   dummy_stack;
  rrc_nr_args_t rrc_nr_args = {};

  rrc_nr_args.supported_bands_nr.push_back(78);
  rrc_nr_args.dl_nr_arfcn  = 636666;
  rrc_nr_args.ssb_nr_arfcn = 636384;
  rrc_nr_args.scs = rrc_nr_args.ssb_scs = srsran_subcarrier_spacing_30kHz;
  rrc_nr_args.nof_prb                   = 51;
  rrc_nr_args.srate_hz                  = 23.04e6;

  TESTASSERT(rrc_nr.init(&dummy_phy,
                         &dummy_mac,
                         &dummy_rlc,
                         &dummy_pdcp,
                         &dummy_sdap,
                         &dummy_gw,
                         &dummy_nas,
                         nullptr,
                         &dummy_sim,
                         task_sched.get_timer_handler(),
                         &dummy_stack,
                         rrc_nr_args) == SRSRAN_SUCCESS);
  TESTASSERT(select_tdd_cell(rrc_nr, dummy_phy, rrc_nr_args, 0) == SRSRAN_SUCCESS);
  auto sib = n78_sib1();
  auto pdu = srsran::make_byte_buffer();
  pdu->append_bytes(sib.data(), sib.size());
  rrc_nr.write_pdu_bcch_dlsch(std::move(pdu));
  TESTASSERT(dummy_phy.changes == 1 && dummy_phy.current.prach_nr_tdd);
  rrc_nr.set_phy_config_complete(true);
  task_sched.run_pending_tasks();

  TESTASSERT(dummy_rlc.last_lcid == 0);         // SRB0 transmission
  TESTASSERT(dummy_rlc.last_sdu->N_bytes == 6); // RRC Setup Request is 6 Bytes long

  return SRSRAN_SUCCESS;
}

int rrc_nr_sib1_decoding_test()
{
  srslog::basic_logger& logger = srslog::fetch_basic_logger("RRC-NR");
  logger.set_level(srslog::basic_levels::debug);
  logger.set_hex_dump_max_size(-1);
  srsran::task_scheduler    task_sched{512, 100};
  srsran::task_sched_handle task_sched_handle(&task_sched);
  srsue::rrc_nr             rrc_nr(task_sched_handle);

  dummy_phy     dummy_phy;
  dummy_mac     dummy_mac;
  dummy_rlc     dummy_rlc;
  dummy_pdcp    dummy_pdcp;
  dummy_sdap    dummy_sdap;
  dummy_gw      dummy_gw;
  dummy_nas     dummy_nas;
  dummy_eutra   dummy_eutra;
  dummy_sim     dummy_sim;
  dummy_stack   dummy_stack;
  rrc_nr_args_t rrc_nr_args = {};
  TESTASSERT(rrc_nr.init(&dummy_phy,
                         &dummy_mac,
                         &dummy_rlc,
                         &dummy_pdcp,
                         &dummy_sdap,
                         &dummy_gw,
                         &dummy_nas,
                         &dummy_eutra,
                         &dummy_sim,
                         task_sched.get_timer_handler(),
                         &dummy_stack,
                         rrc_nr_args) == SRSRAN_SUCCESS);

  uint8_t msg[] = {0x74, 0x81, 0x01, 0x70, 0x10, 0x40, 0x04, 0x02, 0x00, 0x00, 0x0e, 0x00, 0x00, 0x33, 0x60, 0x38,
                   0x05, 0x01, 0x00, 0x40, 0x1a, 0x00, 0x00, 0x06, 0x6c, 0x6d, 0x92, 0x21, 0xf3, 0x70, 0x40, 0x20,
                   0x00, 0x00, 0x80, 0x80, 0x00, 0x41, 0x06, 0x80, 0xa0, 0x90, 0x9c, 0x20, 0x08, 0x55, 0x19, 0x40,
                   0x00, 0x00, 0x33, 0xa1, 0xc6, 0xd9, 0x22, 0x40, 0x00, 0x00, 0x20, 0xb8, 0x94, 0x63, 0xc0, 0x09,
                   0x28, 0x44, 0x1b, 0x7e, 0xad, 0x8e, 0x1d, 0x00, 0x9e, 0x2d, 0xa3, 0x0a};

  srsran::unique_byte_buffer_t pdu = srsran::make_byte_buffer();
  memcpy(pdu->msg, msg, sizeof(msg));
  pdu->N_bytes = sizeof(msg);

  rrc_nr.write_pdu_bcch_dlsch(std::move(pdu));
  task_sched.run_pending_tasks();

  return SRSRAN_SUCCESS;
}

int rrc_nr_setup_test()
{
  srslog::basic_logger& logger = srslog::fetch_basic_logger("RRC-NR");
  logger.set_level(srslog::basic_levels::debug);
  logger.set_hex_dump_max_size(-1);
  srsran::task_scheduler    task_sched{512, 100};
  srsran::task_sched_handle task_sched_handle(&task_sched);
  srsue::rrc_nr             rrc_nr(task_sched_handle);

  dummy_phy     dummy_phy;
  dummy_mac     dummy_mac;
  dummy_rlc     dummy_rlc;
  dummy_pdcp    dummy_pdcp;
  dummy_sdap    dummy_sdap;
  dummy_gw      dummy_gw;
  dummy_nas     dummy_nas;
  dummy_eutra   dummy_eutra;
  dummy_sim     dummy_sim;
  dummy_stack   dummy_stack;
  rrc_nr_args_t rrc_nr_args = {};
  TESTASSERT(rrc_nr.init(&dummy_phy,
                         &dummy_mac,
                         &dummy_rlc,
                         &dummy_pdcp,
                         &dummy_sdap,
                         &dummy_gw,
                         &dummy_nas,
                         &dummy_eutra,
                         &dummy_sim,
                         task_sched.get_timer_handler(),
                         &dummy_stack,
                         rrc_nr_args) == SRSRAN_SUCCESS);

  uint8_t msg[] = {0x20, 0x40, 0x04, 0x05, 0x9a, 0xe0, 0x05, 0x80, 0x08, 0x8b, 0xd7, 0x63, 0x80, 0x83, 0x0f, 0x00, 0x03,
                   0xa0, 0x10, 0x45, 0x41, 0xc2, 0x0a, 0x20, 0x92, 0x40, 0x0c, 0xa8, 0x00, 0x17, 0xf8, 0x00, 0x00, 0x00,
                   0x00, 0x08, 0x37, 0x08, 0x82, 0x00, 0x04, 0x91, 0x12, 0x50, 0x00, 0x04, 0x82, 0x00, 0x00, 0x20, 0x69,
                   0x84, 0x0c, 0x55, 0x92, 0x10, 0x70, 0x00, 0x41, 0x03, 0x08, 0x14, 0x30, 0x72, 0x71, 0x02, 0x45, 0x0b,
                   0x18, 0x34, 0x70, 0xf2, 0x38, 0x01, 0x98, 0x00, 0x85, 0x00, 0xc0, 0x8c, 0xc0, 0x05, 0x28, 0x06, 0x08,
                   0x66, 0x00, 0x31, 0x40, 0x30, 0x63, 0x30, 0x01, 0x0a, 0x03, 0x84, 0x19, 0x80, 0x0a, 0x50, 0x1c, 0x28,
                   0xcc, 0x00, 0x62, 0x80, 0xe1, 0x86, 0x60, 0x02, 0x14, 0x0b, 0x0e, 0x33, 0x00, 0x14, 0xa0, 0x58, 0x80,
                   0x08, 0xc9, 0x04, 0x31, 0x20, 0x11, 0x92, 0x09, 0x62, 0x80, 0x23, 0x24, 0x14, 0xc5, 0x80, 0x46, 0x48,
                   0x2d, 0x8c, 0x00, 0x8c, 0x90, 0x63, 0x1a, 0x01, 0x19, 0x20, 0xd6, 0x38, 0x02, 0x32, 0x41, 0xcc, 0x78,
                   0xc8, 0x02, 0x82, 0x19, 0x01, 0x98, 0x00, 0xc5, 0x02, 0xc8, 0x8c, 0x80, 0x28, 0x25, 0x02, 0x42, 0x18,
                   0x14, 0x40, 0x20, 0x91, 0x00, 0x0a, 0x41, 0x7f, 0xf4, 0xa5, 0x26, 0x31, 0x8d, 0x80};

  srsran::unique_byte_buffer_t pdu = srsran::make_byte_buffer();
  memcpy(pdu->msg, msg, sizeof(msg));
  pdu->N_bytes = sizeof(msg);

  rrc_nr.write_pdu(0, std::move(pdu));
  task_sched.run_pending_tasks();

  return SRSRAN_SUCCESS;
}

int rrc_nr_reconfig_test()
{
  srslog::basic_logger& logger = srslog::fetch_basic_logger("RRC-NR");
  logger.set_level(srslog::basic_levels::debug);
  logger.set_hex_dump_max_size(-1);
  srsran::task_scheduler    task_sched{512, 100};
  srsran::task_sched_handle task_sched_handle(&task_sched);
  srsue::rrc_nr             rrc_nr(task_sched_handle);

  dummy_phy     dummy_phy;
  dummy_mac     dummy_mac;
  dummy_rlc     dummy_rlc;
  dummy_pdcp    dummy_pdcp;
  dummy_sdap    dummy_sdap;
  dummy_gw      dummy_gw;
  dummy_nas     dummy_nas;
  dummy_eutra   dummy_eutra;
  dummy_sim     dummy_sim;
  dummy_stack   dummy_stack;
  rrc_nr_args_t rrc_nr_args = {};
  TESTASSERT(rrc_nr.init(&dummy_phy,
                         &dummy_mac,
                         &dummy_rlc,
                         &dummy_pdcp,
                         &dummy_sdap,
                         &dummy_gw,
                         &dummy_nas,
                         &dummy_eutra,
                         &dummy_sim,
                         task_sched.get_timer_handler(),
                         &dummy_stack,
                         rrc_nr_args) == SRSRAN_SUCCESS);

  uint8_t msg[] = {0x04, 0x8a, 0x80, 0x40, 0x9a, 0x01, 0xe0, 0x02, 0x05, 0xe1, 0xf0, 0x05, 0x00, 0x9a, 0x00, 0x15, 0x84,
                   0x88, 0x8b, 0xd7, 0x63, 0x80, 0x83, 0x2f, 0x00, 0x05, 0x8e, 0x03, 0xea, 0x41, 0xd0, 0x23, 0x00, 0x20,
                   0x25, 0x5f, 0x80, 0xa2, 0xef, 0x22, 0xc8, 0x40, 0xdf, 0x80, 0x1a, 0x00, 0x40, 0x21, 0x8b, 0x80, 0x40,
                   0x70, 0x84, 0xc0, 0x02, 0x40, 0x40, 0x01, 0x8c, 0x4c, 0x40, 0x40, 0x7f, 0xc0, 0x41, 0x82, 0xc0, 0x00,
                   0x42, 0xc0, 0x00, 0x4a, 0x43, 0x40, 0xc0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x82, 0x8b, 0x40,
                   0x01, 0x88, 0x80, 0x40, 0x5e, 0x40, 0x01, 0x80, 0x48, 0x10, 0x40, 0x40, 0x42, 0x5e, 0xc0, 0x12, 0x20,
                   0x20, 0x08, 0x44, 0x00, 0x80, 0x00, 0x04, 0x20, 0x41, 0x82, 0x02, 0x02, 0x02, 0x20, 0xc1, 0x82, 0x02,
                   0x01, 0x01, 0x00, 0x00, 0xc4, 0x08, 0x00, 0x52, 0x18, 0x12, 0x18, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                   0x00, 0x00, 0x22, 0x22, 0x00, 0x00, 0xc4, 0x08, 0x00, 0x52, 0x18, 0x12, 0x18, 0x00, 0x00, 0x00, 0x00,
                   0x00, 0x00, 0x00, 0x00, 0x22, 0x11, 0x00, 0x03, 0x41, 0x02, 0x02, 0x02, 0x02, 0x00, 0x03, 0x41, 0x02,
                   0x02, 0x01, 0x01, 0x09, 0x41, 0xc1, 0x9c, 0xdc, 0x9c, 0xd8, 0x5c, 0x1b, 0x84, 0x80, 0x40};

  srsran::unique_byte_buffer_t pdu = srsran::make_byte_buffer();
  memcpy(pdu->msg, msg, sizeof(msg));
  pdu->N_bytes = sizeof(msg);

  rrc_nr.write_pdu(1, std::move(pdu));
  task_sched.run_pending_tasks();

  return SRSRAN_SUCCESS;
}

// Encode an RRCReconfiguration and deliver it over SRB1, including the nested MasterCellGroup container.
static int configure_bwps(srsue::rrc_nr& ue, const asn1::rrc_nr::serving_cell_cfg_s& dedicated)
{
  asn1::rrc_nr::cell_group_cfg_s group = {};
  if (dedicated.dl_bwp_to_add_mod_list.size() > 0 || dedicated.init_dl_bwp_present) {
    group.phys_cell_group_cfg_present = true;
    group.phys_cell_group_cfg.pdsch_harq_ack_codebook =
        asn1::rrc_nr::phys_cell_group_cfg_s::pdsch_harq_ack_codebook_opts::dynamic_value;
  }
  group.sp_cell_cfg_present                 = true;
  group.sp_cell_cfg.sp_cell_cfg_ded_present = true;
  group.sp_cell_cfg.sp_cell_cfg_ded         = dedicated;
  uint8_t       container[2048]             = {};
  asn1::bit_ref group_bits(container, sizeof(container));
  TESTASSERT(group.pack(group_bits) == asn1::SRSASN_SUCCESS);
  asn1::rrc_nr::dl_dcch_msg_s message;
  auto&                       reconfig            = message.msg.set_c1().set_rrc_recfg().crit_exts.set_rrc_recfg();
  message.msg.c1().rrc_recfg().rrc_transaction_id = 2;
  reconfig.non_crit_ext_present                   = true;
  auto& mcg                                       = reconfig.non_crit_ext.master_cell_group;
  mcg.resize(group_bits.distance_bytes());
  memcpy(mcg.data(), container, mcg.size());
  auto          pdu = srsran::make_byte_buffer();
  asn1::bit_ref bits(pdu->msg, pdu->get_tailroom());
  TESTASSERT(message.pack(bits) == asn1::SRSASN_SUCCESS);
  pdu->N_bytes = bits.distance_bytes();
  ue.write_pdu(1, std::move(pdu));
  return SRSRAN_SUCCESS;
}

static int
read_nr_capabilities(srsue::rrc_nr& ue, dummy_pdcp& pdcp, srsran::task_scheduler& sched, asn1::rrc_nr::ue_nr_cap_s& cap)
{
  asn1::rrc_nr::dl_dcch_msg_s message;
  auto&                       request = message.msg.set_c1().set_ue_cap_enquiry().crit_exts.set_ue_cap_enquiry();
  request.ue_cap_rat_request_list.resize(1);
  request.ue_cap_rat_request_list[0].rat_type = asn1::rrc_nr::rat_type_opts::nr;
  auto          pdu                           = srsran::make_byte_buffer();
  asn1::bit_ref packed(pdu->msg, pdu->get_tailroom());
  TESTASSERT(message.pack(packed) == asn1::SRSASN_SUCCESS);
  pdu->N_bytes = packed.distance_bytes();
  ue.write_pdu(1, std::move(pdu));
  sched.run_pending_tasks();
  TESTASSERT(pdcp.last_sdu != nullptr);

  asn1::cbit_ref              bits(pdcp.last_sdu->msg, pdcp.last_sdu->N_bytes);
  asn1::rrc_nr::ul_dcch_msg_s response;
  TESTASSERT(response.unpack(bits) == asn1::SRSASN_SUCCESS);
  const auto& list = response.msg.c1().ue_cap_info().crit_exts.ue_cap_info().ue_cap_rat_container_list;
  TESTASSERT(list.size() == 1 && list[0].rat_type == asn1::rrc_nr::rat_type_opts::nr);
  asn1::cbit_ref container(list[0].ue_cap_rat_container.data(), list[0].ue_cap_rat_container.size());
  TESTASSERT(cap.unpack(container) == asn1::SRSASN_SUCCESS);
  TESTASSERT(cap.rf_params.supported_band_list_nr.size() == 1);
  return SRSRAN_SUCCESS;
}

static int test_n78_capabilities(srsue::rrc_nr&          ue,
                                 dummy_pdcp&             pdcp,
                                 srsran::task_scheduler& sched,
                                 uint32_t                width,
                                 bool                    initial_15khz,
                                 bool                    dedicated)
{
  using namespace asn1::rrc_nr;
  ue_nr_cap_s cap;
  TESTASSERT(read_nr_capabilities(ue, pdcp, sched, cap) == SRSRAN_SUCCESS);
  const auto& band = cap.rf_params.supported_band_list_nr[0];
  TESTASSERT(band.band_nr == 78 && band.ch_bws_dl_present && band.ch_bws_ul_present);
  // TS 38.306. FR1 uses a ten-bit bitmap plus an extension for 70 MHz and a feature-set flag for 90 MHz.
  const uint32_t bandwidths[] = {10, 15, 20, 25, 30, 40, 50, 60, 70, 80, 90, 100};
  const uint32_t masks[]      = {0x100, 0x180, 0x1c0, 0x1e0, 0x1f0, 0x1f8, 0x1fc, 0x1fe, 0x1fe, 0x1ff, 0x1ff, 0x1ff};
  auto           it           = std::find(std::begin(bandwidths), std::end(bandwidths), width);
  TESTASSERT(it != std::end(bandwidths));
  uint32_t    mask    = masks[it - std::begin(bandwidths)];
  const auto& dl_grid = band.ch_bws_dl.fr1();
  const auto& ul_grid = band.ch_bws_ul.fr1();
  TESTASSERT(dl_grid.scs_minus15k_hz_present == initial_15khz && ul_grid.scs_minus15k_hz_present == initial_15khz);
  TESTASSERT(dl_grid.scs_minus30k_hz_present == !initial_15khz && ul_grid.scs_minus30k_hz_present == !initial_15khz);
  TESTASSERT(dl_grid.scs_minus60k_hz_present == dedicated && ul_grid.scs_minus60k_hz_present == dedicated);
  TESTASSERT((initial_15khz ? dl_grid.scs_minus15k_hz : dl_grid.scs_minus30k_hz).to_number() == mask);
  TESTASSERT((initial_15khz ? ul_grid.scs_minus15k_hz : ul_grid.scs_minus30k_hz).to_number() == mask);
  if (dedicated) {
    TESTASSERT(dl_grid.scs_minus60k_hz.to_number() == mask && ul_grid.scs_minus60k_hz.to_number() == mask);
  }
  TESTASSERT(band.ch_bws_dl_v1590.is_present() == (width >= 70) && band.ch_bws_ul_v1590.is_present() == (width >= 70));
  if (width >= 70) {
    TESTASSERT(band.ch_bws_dl_v1590->fr1().scs_minus30k_hz.to_number() == 0x8000);
    TESTASSERT(band.ch_bws_ul_v1590->fr1().scs_minus30k_hz.to_number() == 0x8000);
    TESTASSERT(band.ch_bws_dl_v1590->fr1().scs_minus60k_hz_present == dedicated);
    TESTASSERT(band.ch_bws_ul_v1590->fr1().scs_minus60k_hz_present == dedicated);
  }
  TESTASSERT(!band.bwp_diff_numerology_present);
  const auto& dl = cap.feature_sets.feature_sets_dl_per_cc;
  const auto& ul = cap.feature_sets.feature_sets_ul_per_cc;
  TESTASSERT(dl.size() == (dedicated ? 2U : 1U) && ul.size() == dl.size());
  for (uint32_t i = 0; i < dl.size(); ++i) {
    uint32_t ceiling = width == 70 ? 80 : width == 90 ? 100 : width;
    uint32_t scs     = i == 1 ? 60 : initial_15khz ? 15 : 30;
    TESTASSERT(dl[i].supported_bw_dl.fr1().to_number() == ceiling &&
               ul[i].supported_bw_ul.fr1().to_number() == ceiling);
    TESTASSERT(dl[i].ch_bw_minus90mhz_present == (width >= 90) && ul[i].ch_bw_minus90mhz_present == (width >= 90));
    TESTASSERT(dl[i].supported_subcarrier_spacing_dl.to_number() == scs);
    TESTASSERT(ul[i].supported_subcarrier_spacing_ul.to_number() == scs);
  }
  return SRSRAN_SUCCESS;
}

// With size zero, exercise the initial BWP. Otherwise select a 60 kHz BWP via RRC.
static int
rrc_nr_tdd_bwp_test(uint32_t width, srsran_subcarrier_spacing_t common_scs, uint32_t size, uint32_t start = 0)
{
  bool initial_15khz = common_scs == srsran_subcarrier_spacing_15kHz;
  bool dedicated     = size != 0;
  using namespace asn1::rrc_nr;
  srsran::task_scheduler    task_sched{512, 100};
  srsran::task_sched_handle handle(&task_sched);
  srsue::rrc_nr             ue(handle);
  dummy_phy                 phy;
  dummy_mac                 mac;
  dummy_rlc                 rlc;
  dummy_pdcp                pdcp;
  dummy_sdap                sdap;
  dummy_gw                  gw;
  dummy_nas                 nas;
  dummy_sim                 sim;
  dummy_stack               stack;
  rrc_nr_args_t             args = {};
  args.supported_bands_nr.push_back(78);
  args.dl_nr_arfcn  = 636666;
  args.ssb_nr_arfcn = width < 20 ? 636672 : 636384;
  args.ssb_scs      = srsran_subcarrier_spacing_30kHz;
  args.scs          = common_scs;
  args.nof_prb      = srsran_fr1_nof_prb(width, args.scs);
  args.srate_hz     = std::max(15360000U, srsran_min_symbol_sz_rb(args.nof_prb) * SRSRAN_SUBC_SPACING_NR(args.scs));
  TESTASSERT(
      ue.init(&phy, &mac, &rlc, &pdcp, &sdap, &gw, &nas, nullptr, &sim, task_sched.get_timer_handler(), &stack, args) ==
      SRSRAN_SUCCESS);

  TESTASSERT(select_tdd_cell(ue, phy, args, (args.nof_prb == 24 || initial_15khz) ? 2 : 0) == SRSRAN_SUCCESS);
  // Adapt the SCS-specific grids in SIB1 from the 20 MHz OCUDU test cell.
  auto                            sib = n78_sib1();
  asn1::cbit_ref                  sib_bits(sib.data(), sib.size());
  asn1::rrc_nr::bcch_dl_sch_msg_s broadcast;
  TESTASSERT(broadcast.unpack(sib_bits) == asn1::SRSASN_SUCCESS);
  auto& common               = broadcast.msg.c1().sib_type1().serving_cell_cfg_common;
  auto& dl_common            = common.dl_cfg_common;
  auto& ul_common            = common.ul_cfg_common;
  auto& initial              = dl_common.init_dl_bwp.generic_params;
  initial.subcarrier_spacing = initial_15khz ? subcarrier_spacing_opts::khz15 : subcarrier_spacing_opts::khz30;
  initial.location_and_bw    = srsran_ra_type2_to_riv(args.nof_prb, 0, SRSRAN_MAX_PRB_NR);
  ul_common.init_ul_bwp.generic_params                = initial;
  auto& initial_grid                                  = dl_common.freq_info_dl.scs_specific_carrier_list[0];
  initial_grid.subcarrier_spacing                     = initial.subcarrier_spacing;
  initial_grid.carrier_bw                             = args.nof_prb;
  ul_common.freq_info_ul.scs_specific_carrier_list[0] = initial_grid;
  if (initial_15khz) {
    auto& tdd                         = common.tdd_ul_dl_cfg_common;
    tdd.ref_subcarrier_spacing        = subcarrier_spacing_opts::khz15;
    tdd.pattern1.dl_ul_tx_periodicity = tdd_ul_dl_pattern_s::dl_ul_tx_periodicity_opts::ms5;
    tdd.pattern1.nrof_dl_slots        = 3;
    tdd.pattern1.nrof_ul_slots        = 1;
    ul_common.init_ul_bwp.rach_cfg_common.setup().msg1_subcarrier_spacing = subcarrier_spacing_opts::khz15;
  }
  if (dedicated) {
    scs_specific_carrier_s extra = {};
    extra.subcarrier_spacing     = subcarrier_spacing_opts::khz60;
    extra.carrier_bw             = srsran_fr1_nof_prb(width, srsran_subcarrier_spacing_60kHz);
    dl_common.freq_info_dl.scs_specific_carrier_list.push_back(extra);
    ul_common.freq_info_ul.scs_specific_carrier_list.push_back(extra);
  }
  auto          pdu = srsran::make_byte_buffer();
  asn1::bit_ref bits(pdu->msg, pdu->get_tailroom());
  TESTASSERT(broadcast.pack(bits) == asn1::SRSASN_SUCCESS);
  pdu->N_bytes = bits.distance_bytes();
  ue.write_pdu_bcch_dlsch(std::move(pdu));
  TESTASSERT(phy.changes == 1 && phy.current.carrier.nof_prb == args.nof_prb && phy.current.prach_nr_tdd);
  TESTASSERT(phy.current.apply_t_offset);
  ue.set_phy_config_complete(true);
  task_sched.run_pending_tasks();
  TESTASSERT(rlc.last_lcid == 0 && rlc.last_sdu != nullptr && rlc.last_sdu->N_bytes == 6);

  TESTASSERT(test_n78_capabilities(ue, pdcp, task_sched, width, initial_15khz, dedicated) == SRSRAN_SUCCESS);
  auto reconfigure = [&](const serving_cell_cfg_s& update) {
    pdcp.last_sdu.reset();
    unsigned changes = phy.changes;
    TESTASSERT(configure_bwps(ue, update) == SRSRAN_SUCCESS);
    task_sched.run_pending_tasks();
    TESTASSERT(pdcp.last_sdu == nullptr);
    if (phy.fail_on_completion) {
      ue.set_phy_config_complete(false);
      TESTASSERT(pdcp.last_sdu == nullptr);
    } else if (phy.changes != changes) {
      TESTASSERT(!phy.current.apply_t_offset);
      ue.set_phy_config_complete(true);
      TESTASSERT(pdcp.last_sdu != nullptr);
      asn1::cbit_ref              bits(pdcp.last_sdu->msg, pdcp.last_sdu->N_bytes);
      asn1::rrc_nr::ul_dcch_msg_s reply;
      TESTASSERT(reply.unpack(bits) == asn1::SRSASN_SUCCESS);
      TESTASSERT(reply.msg.c1().type() == asn1::rrc_nr::ul_dcch_msg_type_c::c1_c_::types::rrc_recfg_complete);
      TESTASSERT(reply.msg.c1().rrc_recfg_complete().rrc_transaction_id == 2);
    }
    return SRSRAN_SUCCESS;
  };

  // Reuse the dedicated channel layout from a 24 PRB OCUDU test cell. Only the RRC container is needed.
  asn1::dyn_octstring mcg;
  mcg.from_string(
      "5c00b001117aec701061e0007c0204683c080004120981950001f0000000000306e1084001e202ca00418000001034c080928500"
      "001c4800089aabe420c00082061028626102450b183470f00000850000800b50001000850101800b50102000850202800b502030"
      "00850303800b5030405d04012174120505d05016174160605d0601a1741a0705d0701e014108125c97258c0a1c3f456789bc9a07"
      "4820f177e060870000000e3ff5988d53544a0580000865d80000020000000000000c22b5514011c0040082080000840171003808"
      "1042000010802e10070202104000021005c200e060410800004200b8601c10084100000840170c0028000001043010203040382c"
      "00000e20000001002000403000404801100520000118800f38e000");
  asn1::cbit_ref   mcg_bits(mcg.data(), mcg.size());
  cell_group_cfg_s reference;
  TESTASSERT(reference.unpack(mcg_bits) == asn1::SRSASN_SUCCESS);
  const auto&        channels = reference.sp_cell_cfg.sp_cell_cfg_ded;
  serving_cell_cfg_s config   = {};
  config.ul_cfg_present       = true;
  config.dl_bwp_to_add_mod_list.resize(1);
  config.ul_cfg.ul_bwp_to_add_mod_list.resize(1);
  auto& dl  = config.dl_bwp_to_add_mod_list[0];
  auto& ul  = config.ul_cfg.ul_bwp_to_add_mod_list[0];
  dl.bwp_id = ul.bwp_id = 1;
  dl.bwp_common_present = ul.bwp_common_present = true;
  dl.bwp_common.generic_params.location_and_bw =
      srsran_ra_type2_to_riv(dedicated ? size : args.nof_prb, start, SRSRAN_MAX_PRB_NR);
  dl.bwp_common.generic_params.subcarrier_spacing = subcarrier_spacing_opts::khz60;
  ul.bwp_common.generic_params                    = dl.bwp_common.generic_params;
  dl.bwp_ded_present = ul.bwp_ded_present = true;
  dl.bwp_ded                              = channels.init_dl_bwp;
  ul.bwp_ded                              = channels.ul_cfg.init_ul_bwp;
  if (dedicated && size < 24) {
    // On 10 and 15 MHz carriers fit two CCEs in a six-PRB CORESET and relocate the edge PUCCH resources.
    auto& pdcch   = dl.bwp_ded.pdcch_cfg.setup();
    auto& coreset = pdcch.ctrl_res_set_to_add_mod_list[0];
    coreset.freq_domain_res.from_number(1ULL << 44U);
    coreset.dur      = 2;
    auto& candidates = pdcch.search_spaces_to_add_mod_list[0].nrof_candidates;
    TESTASSERT(asn1::number_to_enum(candidates.aggregation_level1, 2));
    TESTASSERT(asn1::number_to_enum(candidates.aggregation_level2, 0));
    TESTASSERT(asn1::number_to_enum(candidates.aggregation_level4, 0));
    TESTASSERT(asn1::number_to_enum(candidates.aggregation_level8, 0));
    TESTASSERT(asn1::number_to_enum(candidates.aggregation_level16, 0));
    for (auto& resource : ul.bwp_ded.pucch_cfg.setup().res_to_add_mod_list) {
      if (resource.start_prb >= 12) {
        resource.start_prb -= 24 - size;
      }
      if (resource.second_hop_prb_present && resource.second_hop_prb >= 12) {
        resource.second_hop_prb -= 24 - size;
      }
    }
  }
  auto& pusch                                = ul.bwp_ded.pusch_cfg.setup();
  pusch.pusch_time_domain_alloc_list_present = true;
  auto& allocations                          = pusch.pusch_time_domain_alloc_list.set_setup();
  allocations.resize(1);
  allocations[0].map_type                           = pusch_time_domain_res_alloc_s::map_type_opts::type_a;
  allocations[0].k2_present                         = true;
  allocations[0].k2                                 = dedicated ? 8 : 4;
  allocations[0].start_symbol_and_len               = 27;
  ul.bwp_ded.pucch_cfg.setup().dl_data_to_ul_ack[0] = allocations[0].k2;
  if (!dedicated) {
    serving_cell_cfg_s initial_config  = {};
    initial_config.init_dl_bwp_present = initial_config.ul_cfg_present = initial_config.ul_cfg.init_ul_bwp_present =
        true;
    initial_config.init_dl_bwp        = dl.bwp_ded;
    initial_config.ul_cfg.init_ul_bwp = ul.bwp_ded;
    TESTASSERT(reconfigure(initial_config) == SRSRAN_SUCCESS);
    TESTASSERT(phy.changes == 2 && phy.current.carrier.scs == common_scs);
    TESTASSERT(phy.current.ssb.scs == srsran_subcarrier_spacing_30kHz && phy.current.prach_nr_tdd);
    return test_bwp_channels(phy.current, phy.current);
  }
  TESTASSERT(reconfigure(config) == SRSRAN_SUCCESS);
  TESTASSERT(phy.changes == 2 && phy.current.active_bwp_id == 0 && phy.current.nof_dl_bwp == 1);
  auto               initial_cfg               = phy.current;
  serving_cell_cfg_s select                    = {};
  select.ul_cfg_present                        = true;
  select.first_active_dl_bwp_id_present        = true;
  select.ul_cfg.first_active_ul_bwp_id_present = true;
  select.first_active_dl_bwp_id = select.ul_cfg.first_active_ul_bwp_id = 1;
  TESTASSERT(reconfigure(select) == SRSRAN_SUCCESS);
  TESTASSERT(phy.changes == 3 && phy.current.active_bwp_id == 1);
  TESTASSERT(phy.current.carrier.scs == srsran_subcarrier_spacing_60kHz);
  TESTASSERT(phy.current.carrier.nof_prb == size && phy.current.carrier.start == start);
  TESTASSERT(phy.current.carrier.grid_offset ==
             6.0f * (2 * start + size) - (initial_15khz ? 1.5f : 3.0f) * args.nof_prb);
  TESTASSERT(phy.current.pdcch.coreset[1].offset_rb == (6 - start % 6) % 6);
  TESTASSERT(phy.current.pdsch.scs_cfg == phy.current.carrier.scs &&
             phy.current.pusch.scs_cfg == phy.current.carrier.scs);
  TESTASSERT(phy.current.pdcch.coreset_present[1] && phy.current.pdcch.search_space_present[2]);
  TESTASSERT(!phy.current.prach_nr_tdd && phy.current.pucch.enabled);
  TESTASSERT(phy.current.ssb.scs == srsran_subcarrier_spacing_30kHz);
  auto dci = phy.current.get_dci_cfg();
  TESTASSERT(dci.bwp_dl_initial_bw == args.nof_prb && dci.bwp_ul_initial_bw == args.nof_prb);
  TESTASSERT(dci.bwp_dl_active_bw == size && dci.bwp_ul_active_bw == size && dci.nof_dl_bwp == 1 &&
             dci.nof_ul_bwp == 1);

  TESTASSERT(test_bwp_channels(phy.current, initial_cfg) == SRSRAN_SUCCESS);

  if (width != 20 || initial_15khz) {
    return SRSRAN_SUCCESS;
  }

  // Reject an out-of-band control assignment without replacing the saved channel definitions.
  auto invalid                                                                                        = config;
  invalid.ul_cfg.ul_bwp_to_add_mod_list[0].bwp_ded.pucch_cfg.setup().res_to_add_mod_list[0].start_prb = 24;
  TESTASSERT(reconfigure(invalid) == SRSRAN_SUCCESS);
  TESTASSERT(phy.changes == 3 && phy.current.active_bwp_id == 1);
  invalid = config;
  invalid.dl_bwp_to_add_mod_list[0].bwp_ded.pdcch_cfg.setup().ctrl_res_set_to_add_mod_list[0].freq_domain_res.set(0,
                                                                                                                  true);
  TESTASSERT(reconfigure(invalid) == SRSRAN_SUCCESS);
  TESTASSERT(phy.changes == 3 && phy.current.active_bwp_id == 1);

  // A PUSCH-only modification retains PDCCH, PDSCH and PUCCH. Also update the inactive initial BWP.
  serving_cell_cfg_s partial = {};
  partial.ul_cfg_present     = true;
  partial.ul_cfg.ul_bwp_to_add_mod_list.resize(1);
  auto& modification                     = partial.ul_cfg.ul_bwp_to_add_mod_list[0];
  modification.bwp_id                    = 1;
  modification.bwp_ded_present           = true;
  modification.bwp_ded.pusch_cfg_present = true;
  modification.bwp_ded.pusch_cfg         = ul.bwp_ded.pusch_cfg;
  modification.bwp_ded.pusch_cfg.setup().pusch_time_domain_alloc_list.setup()[0].k2 = 9;
  partial.ul_cfg.init_ul_bwp_present                                                = true;
  partial.ul_cfg.init_ul_bwp                                                        = channels.ul_cfg.init_ul_bwp;
  partial.ul_cfg.init_ul_bwp.pucch_cfg.setup().dl_data_to_ul_ack[0]                 = 6;
  TESTASSERT(reconfigure(partial) == SRSRAN_SUCCESS);
  TESTASSERT(phy.changes == 4 && phy.current.active_bwp_id == 1);
  TESTASSERT(phy.current.pusch.dedicated_time_ra[0].k == 9 && phy.current.harq_ack.dl_data_to_ul_ack[0] == 8);
  TESTASSERT(phy.current.pucch.enabled && phy.current.pdcch.coreset_present[1]);

  // A failed change must not invalidate the current configuration or discard the saved initial BWP.
  select.first_active_dl_bwp_id = 0;
  TESTASSERT(reconfigure(select) == SRSRAN_SUCCESS);
  TESTASSERT(phy.changes == 4 && phy.current.active_bwp_id == 1);
  select.ul_cfg.first_active_ul_bwp_id = 0;
  phy.srate_hz                         = 15.36e6;
  TESTASSERT(reconfigure(select) == SRSRAN_SUCCESS);
  TESTASSERT(phy.changes == 4 && phy.current.active_bwp_id == 1);
  phy.srate_hz = args.srate_hz;
  // A worker can reject the configuration after the synchronous checks. A partial update must still use BWP 1.
  phy.fail_on_completion = true;
  TESTASSERT(reconfigure(select) == SRSRAN_SUCCESS);
  TESTASSERT(phy.changes == 4 && phy.current.active_bwp_id == 1);
  phy.fail_on_completion = false;
  TESTASSERT(reconfigure(partial) == SRSRAN_SUCCESS);
  TESTASSERT(phy.changes == 5 && phy.current.active_bwp_id == 1 && phy.current.pusch.dedicated_time_ra[0].k == 9);

  select.dl_bwp_to_release_list.push_back(1);
  select.ul_cfg.ul_bwp_to_release_list.push_back(1);
  TESTASSERT(reconfigure(select) == SRSRAN_SUCCESS);
  TESTASSERT(phy.changes == 6 && phy.current.active_bwp_id == 0);
  TESTASSERT(phy.current.carrier.scs == srsran_subcarrier_spacing_30kHz && phy.current.carrier.nof_prb == 51);
  TESTASSERT(phy.current.pucch.enabled && phy.current.harq_ack.dl_data_to_ul_ack[0] == 6);
  TESTASSERT(phy.current.prach_nr_tdd && phy.current.nof_dl_bwp == 0 && phy.current.nof_ul_bwp == 0);
  return SRSRAN_SUCCESS;
}

static int
test_n257_cell(uint32_t width, uint32_t ssb_arfcn, uint32_t coreset0_idx, const char* sib1_hex, bool mapped_ssb = false)
{
  srsran::task_scheduler    task_sched{512, 100};
  srsran::task_sched_handle handle(&task_sched);
  srsue::rrc_nr             ue(handle);
  dummy_phy                 phy;
  dummy_mac                 mac;
  dummy_rlc                 rlc;
  dummy_pdcp                pdcp;
  dummy_sdap                sdap;
  dummy_gw                  gw;
  dummy_nas                 nas;
  dummy_sim                 sim;
  dummy_stack               stack;
  rrc_nr_args_t             args = {};
  args.supported_bands_nr.push_back(257);
  args.dl_nr_arfcn  = mapped_ssb ? 2079161 : 2079163;
  args.ssb_nr_arfcn = ssb_arfcn;
  args.ssb_scs = args.scs = srsran_subcarrier_spacing_120kHz;
  args.nof_prb            = srsran_fr2_nof_prb(width, args.scs);
  args.srate_hz           = srsran_min_symbol_sz_rb(args.nof_prb) * 120000;
  TESTASSERT(
      ue.init(&phy, &mac, &rlc, &pdcp, &sdap, &gw, &nas, nullptr, &sim, task_sched.get_timer_handler(), &stack, args) ==
      SRSRAN_SUCCESS);
  TESTASSERT(select_tdd_cell(ue, phy, args, coreset0_idx, mapped_ssb) == SRSRAN_SUCCESS);
  TESTASSERT(phy.current.ssb.pattern == SRSRAN_SSB_PATTERN_D);
  const double center_hz = mapped_ssb ? 27999.72e6 : 27999.84e6;
  TESTASSERT(phy.current.carrier.dl_center_frequency_hz == center_hz);
  TESTASSERT(phy.current.carrier.ul_center_frequency_hz == center_hz);

  asn1::dyn_octstring sib;
  sib.from_string(sib1_hex);
  auto pdu = srsran::make_byte_buffer();
  pdu->append_bytes(sib.data(), sib.size());
  ue.write_pdu_bcch_dlsch(std::move(pdu));
  const auto& cfg = phy.current;
  TESTASSERT(phy.changes == 1 && cfg.carrier.nof_prb == args.nof_prb && cfg.carrier.scs == args.scs);
  TESTASSERT(cfg.apply_t_offset && cfg.t_offset == 13792);
  TESTASSERT(cfg.prach_nr_tdd && cfg.prach.config_idx == 112 && cfg.prach.zero_corr_zone == 13);
  TESTASSERT(cfg.prach.num_ra_preambles == 4);
  TESTASSERT(cfg.prach.freq_offset == (args.nof_prb - 12) / 2);
  TESTASSERT(cfg.duplex.tdd.pattern1.period_us == 1250);
  TESTASSERT(cfg.duplex.tdd.pattern1.nof_dl_symbols == 8);
  for (uint32_t slot = 0; slot != 80; ++slot) {
    TESTASSERT(srsran_duplex_nr_is_ul(&cfg.duplex, args.scs, slot) == (slot % 10 >= 3));
    TESTASSERT(srsran_duplex_nr_is_dl(&cfg.duplex, args.scs, slot) == (slot % 10 < 3));
  }
  ue.set_phy_config_complete(true);
  task_sched.run_pending_tasks();
  TESTASSERT(rlc.last_lcid == 0 && rlc.last_sdu != nullptr && rlc.last_sdu->N_bytes == 6);

  asn1::rrc_nr::ue_nr_cap_s cap;
  TESTASSERT(read_nr_capabilities(ue, pdcp, task_sched, cap) == SRSRAN_SUCCESS);
  TESTASSERT(cap.rf_params.supported_band_list_nr[0].band_nr == 257 && cap.phy_params.phy_params_fr2_present);
  const auto& dl = cap.feature_sets.feature_sets_dl_per_cc;
  const auto& ul = cap.feature_sets.feature_sets_ul_per_cc;
  TESTASSERT(dl.size() == 1 && ul.size() == 1);
  TESTASSERT(dl[0].supported_subcarrier_spacing_dl.to_number() == 120 &&
             dl[0].supported_bw_dl.fr2().to_number() == width);
  TESTASSERT(ul[0].supported_subcarrier_spacing_ul.to_number() == 120 &&
             ul[0].supported_bw_ul.fr2().to_number() == width);
  return SRSRAN_SUCCESS;
}

int main(int argc, char** argv)
{
  srslog::init();
  if (argc == 2 && std::string(argv[1]) == "--tdd-bwp") {
    return rrc_nr_tdd_bwp_test(20, srsran_subcarrier_spacing_30kHz, 24);
  }

  if (argc == 2 && std::string(argv[1]) == "--n257") {
    // BCCH-DL-SCH captures from the 120 kHz OpenISAC-Edge cell at each FR2 channel bandwidth.
    TESTASSERT(
        test_n257_cell(
            50,
            2079163,
            1,
            "748101701040040200000e000cd8001805212000182000c3e02050c00c429ae1b3704020000100800041a23524121304803f"
            "70760000c3ee214d7623800ad664b86c3c0593b441b8a37186e38dc81b92372c6fbf56c70f808023301401c162da08a0000000") ==
        SRSRAN_SUCCESS);
    TESTASSERT(
        test_n257_cell(
            50,
            2079163,
            1,
            "748101701040040200000e000cd8001805212000182000c3e02050c00c429ae1b3704020000100800041a23524121304803f"
            "70720000c3ee214d7623800ad664b86c3c0593b441b8a37186e38dc81b92372c6fbf56c70f808023301401c162da08a0000000",
            true) == SRSRAN_SUCCESS);
    TESTASSERT(
        test_n257_cell(
            100,
            2078875,
            1,
            "748101701040040200000e000cd80018052120002c2000c82020518c0c8ba6e1b3704020000100800041a23524121304803f"
            "6d460000c82e45d37623801bd664b86c3c0593b441b8a37186e38dc81b92372c6fbf56c70f808023301401c162da08a0000000") ==
        SRSRAN_SUCCESS);
    TESTASSERT(
        test_n257_cell(
            200,
            2078011,
            1,
            "748101701040040200000e000cd8001805212000202000d0602053180d1972e1b3704020000100800041a23524121304803f"
            "67160000d06e8cb97623803cd664b86c3c0593b441b8a37186e38dc81b92372c6fbf56c70f808023301401c162da08a0000000") ==
        SRSRAN_SUCCESS);
    TESTASSERT(
        test_n257_cell(
            400,
            2076283,
            0,
            "748101701040040200000e000cd8001805212000082000e0e02056300c1bece1b3704020000100800041a23524121304803f"
            "5ab60000e0ee0df67623807ed664b86c3c0593b441b8a37186e38dc81b92372c6fbf56c70f808023301401c162da08a0000000") ==
        SRSRAN_SUCCESS);
    return SRSRAN_SUCCESS;
  }

  if (argc == 2 && std::string(argv[1]) == "--tdd-grids") {
    TESTASSERT(rrc_nr_tdd_bwp_test(40, srsran_subcarrier_spacing_30kHz, 27, 3) == SRSRAN_SUCCESS);
    for (uint32_t width : {10U, 15U, 20U, 25U, 30U, 40U, 50U, 60U, 70U, 80U, 90U, 100U}) {
      uint32_t prbs_60khz = srsran_fr1_nof_prb(width, srsran_subcarrier_spacing_60kHz);
      TESTASSERT(rrc_nr_tdd_bwp_test(width, srsran_subcarrier_spacing_30kHz, 0) == SRSRAN_SUCCESS);
      if (width != 20) {
        TESTASSERT(rrc_nr_tdd_bwp_test(width, srsran_subcarrier_spacing_30kHz, prbs_60khz) == SRSRAN_SUCCESS);
      }
      if (width <= 50) {
        TESTASSERT(rrc_nr_tdd_bwp_test(width, srsran_subcarrier_spacing_15kHz, 0) == SRSRAN_SUCCESS);
        TESTASSERT(rrc_nr_tdd_bwp_test(width, srsran_subcarrier_spacing_15kHz, prbs_60khz) == SRSRAN_SUCCESS);
      }
    }
    return SRSRAN_SUCCESS;
  }

  TESTASSERT(rrc_nr_cap_request_test() == SRSRAN_SUCCESS);
  TESTASSERT(rrc_nsa_reconfig_tdd_test() == SRSRAN_SUCCESS);
  TESTASSERT(rrc_nsa_reconfig_fdd_test() == SRSRAN_SUCCESS);
  TESTASSERT(rrc_nr_setup_request_test() == SRSRAN_SUCCESS);
  TESTASSERT(rrc_nr_sib1_decoding_test() == SRSRAN_SUCCESS);
  TESTASSERT(rrc_nr_setup_test() == SRSRAN_SUCCESS);
  TESTASSERT(rrc_nr_reconfig_test() == SRSRAN_SUCCESS);

  return SRSRAN_SUCCESS;
}
