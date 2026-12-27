# 5G SA and uplink ISAC with srsUE on n78 and n257

WINGS-UHM Lab extends [srsRAN 4G](https://github.com/srsran/srsRAN_4G) with 5G NR standalone support for **n78 (FR1)** and **n257 (FR2)**. The `data_sim` branch builds two UEs for IP traffic and integrated sensing and communication (ISAC).

| Executable | Uplink traffic |
| --- | --- |
| `srsue` | Standard UE operation with IP traffic over the TUN interface. Ignores `data_sim` settings. |
| `isacue` | Scheduler-driven PUSCH load for CSI capture and multi-UE experiments. Uses the same [UE configuration](srsue/ue.conf.example). |

## NR standalone

These single-carrier, single-layer configurations established PDU sessions with [OpenISAC-Edge](https://github.com/OpenISAC-Edge/OpenISAC-Edge) and [Open5GS](https://open5gs.org/) over ZeroMQ.

| Band | Duplex | SSB / common SCS | Verified channel widths (MHz) |
| --- | --- | --- | --- |
| [n78](srsue/n78-sa.md) | TDD | 30 / 30 kHz | 10, 15, 20, 25, 30, 40, 50, 60, 70, 80, 90, 100 |
| [n257](srsue/n257-sa.md) | TDD | 120 / 120 kHz | 50, 100, 200, 400 |
| n3 | FDD | 15 / 15 kHz | 5, 10, 15, 20 |

On n78, 15 kHz common SCS and [60 kHz dedicated BWPs](srsue/n78-sa.md#activating-a-60-khz-bwp) have PHY and RRC test coverage. The n3 tests at 5 and 10 MHz use `expert.lte_sample_rates = true`.

## Uplink ISAC

After PDU session establishment, `isacue` reports demand to the gNB and fills scheduled grants with reproducible MAC padding. Capture [uplink CSI](https://github.com/WINGS-UHM/O-RAN/tree/main/configs#capture-uplink-csi) from PUSCH DM-RS. Padding contributes no IP throughput.

Under `[rat.nr]`, [`data_sim`](srsue/data-sim.md) targets a percentage of available uplink PRB-symbols. The default is `0` (disabled). At `100` the UE reports a continuous backlog. The gNB controls allocation.

| `data_sim_mode` | Behavior with a nonzero target |
| --- | --- |
| `exclusive` (default) | Discards new uplink IP packets on the selected bearer. |
| `adaptive` | Prioritizes IP traffic and fills the gap to the target. |
| `additive` | Requests simulated load in addition to IP traffic. |

<details>
<summary>n78 encoder cache measurements</summary>

The [LDPC cache](srsue/hdr/phy/nr/ulsch_cache.h) reuses encoded blocks when the payload and coding parameters match. Rate matching and modulation run for each grant.

| Target | Granted grid share | PUSCH slots/s | MAC padding (Mb/s) | Cache hit rate | Mean µs/encode | Encoder ms/s |
| ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 100% | 95.4% | 1,400 | 49.36 | 100.0% | 92.2 | 129.1 |
| 95% | 95.1% | 1,400 | 49.18 | 90.3% | 97.0 | 135.8 |
| 90% | 90.0% | 1,377 | 46.59 | 75.0% | 101.6 | 139.9 |
| 80% | 80.0% | 1,252 | 41.39 | 71.0% | 99.6 | 124.7 |
| 50% | 50.0% | 850 | 25.94 | 48.7% | 105.2 | 89.4 |

Each row averages three seconds of radio time in exclusive mode on commit `15b78aaeb` with one UE, 20 MHz, 51 PRBs and a `DDSUUUUUUU` pattern over ZeroMQ. Hit rates cover eligible blocks. Encoder time sums all workers.

</details>

## NR channel emulation

Both UEs support independent `[channel.ul]` and `[channel.dl]` settings on ZeroMQ and UHD. All effects default to off. Uplink effects change the transmitted IQ. Downlink effects run before synchronization and decoding.

- [Doppler](srsue/nr-doppler.md) supports a constant shift, sinusoidal motion, a high-speed train model and CSV replay. [Compare 2 Hz and 5 Hz motion in CSI](srsue/nr-doppler.md#compare-2-hz-and-5-hz-motion).
- [Noise and multipath](srsue/nr-doppler.md#noise-and-multipath) support AWGN and EPA, EVA or ETU fading with a configurable maximum Doppler frequency.

## Install on Ubuntu

```sh
sudo apt-get update
sudo apt-get install -y git build-essential cmake pkg-config iproute2 \
  libfftw3-dev libmbedtls-dev libboost-program-options-dev libboost-system-dev \
  libconfig++-dev libsctp-dev libpcsclite-dev libzmq3-dev
```

For USRP support, install `libuhd-dev` and `uhd-host` before configuring CMake.

### Build, test and install

```sh
git clone --branch data_sim https://github.com/WINGS-UHM/srsRAN_4G.git
cd srsRAN_4G
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DENABLE_ZEROMQ=ON -DENABLE_WERROR=OFF
cmake --build build --parallel "$(nproc)"
ctest --test-dir build --parallel "$(nproc)" --output-on-failure
```

Use `-DENABLE_ALL_TEST=ON` for extended parameter sweeps. For a system installation, run `sudo cmake --install build` followed by `sudo ldconfig`.

## ZeroMQ on one Linux host

Start Open5GS with a subscriber matching the [lab profiles](https://github.com/WINGS-UHM/O-RAN/tree/main/configs) (PLMN `00101`, TAC `7`, DNN `srsapn`). From the repository root, start the 20 MHz n78 cell.

```sh
git clone --depth 1 https://github.com/WINGS-UHM/O-RAN.git ../O-RAN
sudo ip netns add ue1  # Once per boot
gnb -c ../O-RAN/configs/gnb_n78_zmq.yml
```

After the gNB connects to the AMF, launch one UE in a second terminal from the repository root.

```sh
# Standard IP traffic
sudo ./build/srsue/src/srsue ../O-RAN/configs/ue_n78_zmq.conf

# Continuous uplink load for sensing
sudo ./build/srsue/src/isacue ../O-RAN/configs/ue_n78_zmq.conf \
  --rat.nr.data_sim=100 --rat.nr.data_sim_mode=exclusive
```

For 50 MHz n257, use `gnb_n257_zmq.yml` and `ue_n257_zmq.conf`.

## USRP B200 and X310

The [UHD profiles](https://github.com/WINGS-UHM/O-RAN/tree/main/configs#uhd-timing-and-gain) pair a B200 UE with an X310 gNB using shared 10 MHz and 1 PPS references. For external converters, [`rf.dl_freq_Hz` and `rf.ul_freq_Hz`](srsue/n257-sa.md#frequency-overrides-for-external-converters) tune RX and TX independently while retaining the logical NR-ARFCN. Check sample-rate and transport limits before using FR2 profiles.

Optional `,tx_recovery=fast` in the UE's UHD `device_args` preserves queued RX samples on TX-only faults. TX recovery and NR channel emulation have software test coverage. USRP validation is pending.

## License and attribution

Original srsRAN 4G software © 2013–2026 Software Radio Systems Limited. See the [upstream project](https://github.com/srsran/srsRAN_4G) and [documentation](https://docs.srsran.com/projects/4g/).

WINGS-UHM Lab extended [srsUE](srsue/) with NR plotting, single-channel PPS synchronization, n78 and n257 standalone operation, uplink load generation and channel emulation. The LTE suite includes [srsENB](srsenb/) and [srsEPC](srsepc/).

This fork is distributed under the [GNU Affero General Public License v3.0 or later](LICENSE) (`AGPL-3.0-or-later`). See the [copyright notices](COPYRIGHTS.txt) and [third-party licenses](LICENSES/).
