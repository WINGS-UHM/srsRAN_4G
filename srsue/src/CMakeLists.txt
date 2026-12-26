# SPDX-FileCopyrightText: Copyright (C) 2013-2026 Software Radio Systems Limited
# SPDX-License-Identifier: AGPL-3.0-or-later

add_subdirectory(phy)
add_subdirectory(stack)
add_subdirectory(test)

# Link libstdc++ and libgcc
if(BUILD_STATIC)
  set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} -static-libstdc++ -static-libgcc")
endif(BUILD_STATIC)

if (RPATH)
  set(CMAKE_BUILD_WITH_INSTALL_RPATH TRUE)
endif (RPATH)

add_library(srsue_app STATIC ue.cc metrics_stdout.cc metrics_csv.cc metrics_json.cc)

set(SRSUE_SOURCES srsue_phy srsue_stack srsue_upper srsue_mac srsue_rrc srslog system)
set(SRSRAN_SOURCES srsran_common srsran_mac srsran_phy srsran_radio srsran_gtpu srsran_rlc srsran_pdcp rrc_asn1 srslog support system)

set(SRSUE_SOURCES ${SRSUE_SOURCES} srsue_nr_stack srsue_rrc_nr srsue_mac_nr)
set(SRSRAN_SOURCES ${SRSRAN_SOURCES} rrc_nr_asn1 ngap_nr_asn1)

target_link_libraries(srsue_app ${SRSUE_SOURCES}
                                ${SRSRAN_SOURCES}
                                ${CMAKE_THREAD_LIBS_INIT}
                                ${Boost_LIBRARIES}
                                ${ATOMIC_LIBS})

# Only the isacue argument parser can enable simulated NR uplink traffic.
add_executable(srsue main.cc)
target_link_libraries(srsue srsue_app)

add_executable(isacue main.cc)
target_compile_definitions(isacue PRIVATE ISACUE)
target_link_libraries(isacue srsue_app)

if (RPATH)
  set_target_properties(srsue isacue PROPERTIES INSTALL_RPATH ".")
endif (RPATH)

########################################################################
# UE initialization test
########################################################################

if(NOT SRSGUI_FOUND)
# Make sure srsue returns 0 and it does not leak
add_test(srsue_version srsue --version)
add_test(srsue_help srsue --help)
endif(NOT SRSGUI_FOUND)

function(add_invalid_data_sim_test name diagnostic)
  add_test(ue_data_sim_${name} isacue ${CMAKE_SOURCE_DIR}/srsue/ue.conf.example --rf.device_name=zmq ${ARGN})
  set_tests_properties(ue_data_sim_${name} PROPERTIES PASS_REGULAR_EXPRESSION "${diagnostic}" TIMEOUT 10 LABELS "srsue;nr")
endfunction()
add_invalid_data_sim_test(negative "data_sim must be an integer" --rat.nr.data_sim=-1)
add_invalid_data_sim_test(too_high "data_sim must be an integer" --rat.nr.data_sim=101)
add_invalid_data_sim_test(mode "data_sim_mode must be" --rat.nr.data_sim_mode=invalid)
add_invalid_data_sim_test(seed "data_sim_seed must be" --rat.nr.data_sim_seed=4294967296)
add_invalid_data_sim_test(lte "requires a single NR standalone" --rat.nr.data_sim=20)
add_invalid_data_sim_test(nsa "requires a single NR standalone" --rat.nr.nof_carriers=1 --rat.nr.data_sim=20)
add_invalid_data_sim_test(multi_carrier "requires a single NR standalone" --rat.eutra.nof_carriers=0 --rat.nr.nof_carriers=2 --rat.nr.data_sim=20)

# Invalid n78 grids must be rejected by the argument parser before opening a radio.
function(add_n78_invalid_config_test name)
  add_test(${name} srsue ${CMAKE_SOURCE_DIR}/srsue/ue.conf.example --rf.device_name=zmq
           --rat.eutra.nof_carriers=0 --rat.nr.nof_carriers=1 --rat.nr.bands=78 ${ARGN})
  set_tests_properties(${name} PROPERTIES WILL_FAIL TRUE TIMEOUT 10 LABELS "srsue;nr")
endfunction()
add_n78_invalid_config_test(ue_n78_invalid_common_scs --rat.nr.dl_nr_arfcn=636666 --rat.nr.scs=60)
add_n78_invalid_config_test(ue_n78_invalid_ssb_scs --rat.nr.dl_nr_arfcn=636666 --rat.nr.ssb_scs=15)
add_n78_invalid_config_test(ue_n78_invalid_channel --rat.nr.dl_nr_arfcn=368500 --rat.nr.channel_bandwidth_mhz=20)
add_n78_invalid_config_test(ue_n78_invalid_ssb --rat.nr.dl_nr_arfcn=636666 --rat.nr.ssb_nr_arfcn=630000)
add_n78_invalid_config_test(ue_n78_invalid_rate --rat.nr.dl_nr_arfcn=636666 --rat.nr.channel_bandwidth_mhz=20 --rf.srate=15.36e6)
add_n78_invalid_config_test(ue_n78_invalid_width --rat.nr.dl_nr_arfcn=636666 --rat.nr.channel_bandwidth_mhz=5)
add_n78_invalid_config_test(ue_n78_invalid_prbs --rat.nr.dl_nr_arfcn=636666 --rat.nr.channel_bandwidth_mhz=20 --rat.nr.nof_prb=24)
add_n78_invalid_config_test(ue_n78_invalid_max_prbs --rat.nr.dl_nr_arfcn=636666 --rat.nr.channel_bandwidth_mhz=100 --rat.nr.max_nof_prb=52)

# Check the diagnostic too, so a failure opening the radio cannot mask a missing validation.
function(add_n257_invalid_config_test name arfcn diagnostic)
  add_test(ue_n257_${name} srsue ${CMAKE_SOURCE_DIR}/srsue/ue.conf.example --rf.device_name=zmq
           --rat.eutra.nof_carriers=0 --rat.nr.nof_carriers=1 --rat.nr.bands=257 --rat.nr.dl_nr_arfcn=${arfcn} ${ARGN})
  set_tests_properties(ue_n257_${name} PROPERTIES PASS_REGULAR_EXPRESSION "${diagnostic}" TIMEOUT 10 LABELS "srsue;nr")
endfunction()
add_n257_invalid_config_test(common_scs 2079163 "n257 SA requires" --rat.nr.scs=60)
add_n257_invalid_config_test(ssb_scs 2079163 "n257 SA requires" --rat.nr.ssb_scs=240)
add_n257_invalid_config_test(channel 2079162 "outside the n257 channel raster")
add_n257_invalid_config_test(ssb_raster 2079163 "No matching Case D SSB" --rat.nr.ssb_nr_arfcn=2079165)
add_n257_invalid_config_test(ssb_outside 2079163 "outside the configured n257 grid" --rat.nr.ssb_nr_arfcn=2078875)
add_n257_invalid_config_test(width 2079163 "Invalid NR channel bandwidth" --rat.nr.channel_bandwidth_mhz=20)
add_n257_invalid_config_test(prbs 2079163 "inconsistent rat.nr.nof_prb" --rat.nr.channel_bandwidth_mhz=50 --rat.nr.nof_prb=66)
add_n257_invalid_config_test(rate 2079163 "cannot represent the n257 grid" --rf.srate=30.72e6)
add_n257_invalid_config_test(dl_freq 2079163 "Invalid rf.dl_freq_Hz" --rf.dl_freq_Hz=0)
add_n257_invalid_config_test(ul_freq 2079163 "Invalid rf.ul_freq_Hz" --rf.ul_freq_Hz=-1)
add_n257_invalid_config_test(freq_offset 2079163 "Invalid rf.ul_freq_Hz" --rf.ul_freq_Hz=2000000 --rf.freq_offset=-2000000)

# Checks that ue.conf.example is valid and it does not leak memory if RF fails
if (ZEROMQ_FOUND)
  add_test(ue_rf_failure srsue ${CMAKE_SOURCE_DIR}/srsue/ue.conf.example --rf.device_name=zmq)
  add_test(ue_rf_failure_max_channels srsue ${CMAKE_SOURCE_DIR}/srsue/ue.conf.example --rf.device_name=zmq --rf.nof_antennas=4 --rat.eutra.nof_carriers=5)
  add_test(ue_rf_failure_exceeds_channels srsue ${CMAKE_SOURCE_DIR}/srsue/ue.conf.example --rf.device_name=zmq --rf.nof_antennas=5 --rat.eutra.nof_carriers=5)
endif(ZEROMQ_FOUND)

########################################################################
# Option to run command after build (useful for remote builds)
########################################################################
if (NOT ${BUILDUE_CMD} STREQUAL "")
  message(STATUS "Added custom post-build-UE command: ${BUILDUE_CMD}")
  add_custom_command(TARGET srsue POST_BUILD COMMAND ${BUILDUE_CMD})
else(NOT ${BUILDUE_CMD} STREQUAL "")
  message(STATUS "No post-build-UE command defined")
endif (NOT ${BUILDUE_CMD} STREQUAL "")

install(TARGETS srsue isacue DESTINATION ${RUNTIME_DIR} OPTIONAL)
