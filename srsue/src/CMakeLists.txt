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

# Check the parser diagnostic so an unrelated RF startup failure cannot pass the test.
function(add_invalid_ue_test name executable diagnostic)
  add_test(${name} ${executable} ${CMAKE_SOURCE_DIR}/srsue/ue.conf.example --rf.device_name=zmq ${ARGN})
  set_tests_properties(${name} PROPERTIES PASS_REGULAR_EXPRESSION "${diagnostic}" TIMEOUT 10 LABELS "srsue;nr")
endfunction()

set(sa_args --rat.eutra.nof_carriers=0 --rat.nr.nof_carriers=1)
set(n78_args ${sa_args} --rat.nr.bands=78 --rat.nr.dl_nr_arfcn=636666)
set(n257_args ${sa_args} --rat.nr.bands=257 --rat.nr.dl_nr_arfcn=2079163)

add_invalid_ue_test(ue_data_sim_too_high isacue "data_sim must be an integer" --rat.nr.data_sim=101)
add_invalid_ue_test(ue_data_sim_nsa isacue "requires a single NR standalone" --rat.nr.nof_carriers=1 --rat.nr.data_sim=20)
add_invalid_ue_test(ue_n78_invalid_common_scs srsue "n78 requires a 30 kHz SSB" ${n78_args} --rat.nr.scs=60)
add_invalid_ue_test(ue_n78_invalid_rate srsue "cannot represent the n78 grid" ${n78_args}
                    --rat.nr.channel_bandwidth_mhz=20 --rf.srate=15.36e6)
add_invalid_ue_test(ue_n257_ssb_raster srsue "No matching Case D SSB" ${n257_args} --rat.nr.ssb_nr_arfcn=2079165)
add_invalid_ue_test(ue_n257_freq_offset srsue "Invalid rf.ul_freq_Hz" ${n257_args}
                    --rf.ul_freq_Hz=2000000 --rf.freq_offset=-2000000)

# Exercise the remaining configuration boundaries in the extended suite.
if(ENABLE_ALL_TEST)
  add_invalid_ue_test(ue_data_sim_negative isacue "data_sim must be an integer" --rat.nr.data_sim=-1)
  add_invalid_ue_test(ue_data_sim_mode isacue "data_sim_mode must be" --rat.nr.data_sim_mode=invalid)
  add_invalid_ue_test(ue_data_sim_seed isacue "data_sim_seed must be" --rat.nr.data_sim_seed=4294967296)
  add_invalid_ue_test(ue_data_sim_lte isacue "requires a single NR standalone" --rat.nr.data_sim=20)
  add_invalid_ue_test(ue_data_sim_multi_carrier isacue "requires a single NR standalone"
                      --rat.eutra.nof_carriers=0 --rat.nr.nof_carriers=2 --rat.nr.data_sim=20)

  add_invalid_ue_test(ue_n78_invalid_ssb_scs srsue "n78 requires a 30 kHz SSB" ${n78_args} --rat.nr.ssb_scs=15)
  add_invalid_ue_test(ue_n78_invalid_channel srsue "outside the n78 channel raster" ${sa_args}
                      --rat.nr.bands=78 --rat.nr.dl_nr_arfcn=368500 --rat.nr.channel_bandwidth_mhz=20)
  add_invalid_ue_test(ue_n78_invalid_ssb srsue "outside the configured n78 grid" ${n78_args} --rat.nr.ssb_nr_arfcn=630000)
  add_invalid_ue_test(ue_n78_invalid_width srsue "Unsupported n78 initial bandwidth" ${n78_args} --rat.nr.channel_bandwidth_mhz=5)
  add_invalid_ue_test(ue_n78_invalid_prbs srsue "inconsistent rat.nr.nof_prb" ${n78_args}
                      --rat.nr.channel_bandwidth_mhz=20 --rat.nr.nof_prb=24)
  add_invalid_ue_test(ue_n78_invalid_max_prbs srsue "Unsupported n78 initial bandwidth" ${n78_args}
                      --rat.nr.channel_bandwidth_mhz=100 --rat.nr.max_nof_prb=52)

  add_invalid_ue_test(ue_n257_common_scs srsue "n257 SA requires" ${n257_args} --rat.nr.scs=60)
  add_invalid_ue_test(ue_n257_ssb_scs srsue "n257 SA requires" ${n257_args} --rat.nr.ssb_scs=240)
  add_invalid_ue_test(ue_n257_channel srsue "outside the n257 channel raster" ${sa_args}
                      --rat.nr.bands=257 --rat.nr.dl_nr_arfcn=2079162)
  add_invalid_ue_test(ue_n257_ssb_outside srsue "outside the configured n257 grid" ${n257_args} --rat.nr.ssb_nr_arfcn=2078875)
  add_invalid_ue_test(ue_n257_width srsue "Invalid NR channel bandwidth" ${n257_args} --rat.nr.channel_bandwidth_mhz=20)
  add_invalid_ue_test(ue_n257_prbs srsue "inconsistent rat.nr.nof_prb" ${n257_args}
                      --rat.nr.channel_bandwidth_mhz=50 --rat.nr.nof_prb=66)
  add_invalid_ue_test(ue_n257_rate srsue "cannot represent the n257 grid" ${n257_args} --rf.srate=30.72e6)
  add_invalid_ue_test(ue_n257_dl_freq srsue "Invalid rf.dl_freq_Hz" ${n257_args} --rf.dl_freq_Hz=0)
  add_invalid_ue_test(ue_n257_ul_freq srsue "Invalid rf.ul_freq_Hz" ${n257_args} --rf.ul_freq_Hz=-1)
endif()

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
