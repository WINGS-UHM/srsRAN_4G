# srsUE for 5G SA on n78 and n257 with srsRAN 4G

The WINGS-UHM Lab extended [srsUE](srsue/) in this fork of [srsRAN 4G](https://github.com/srsran/srsRAN_4G) to support **5G NR Standalone (5G SA)** on **band n78 (FR1, sub-6 GHz)** and **band n257 (FR2, mmWave)**. Both bands are available on `master`.

You can run this open-source 5G UE, an [OpenISAC-Edge gNB based on OCUDU](https://github.com/OpenISAC-Edge/OpenISAC-Edge) and an [Open5GS](https://open5gs.org/) core on one Linux host. A ZeroMQ (ZMQ) virtual radio lets you test registration, establish an IPv4 PDU session and exchange uplink and downlink traffic without SDR hardware.

[Install on Ubuntu](#install-on-ubuntu) · [Run the ZeroMQ examples](#zeromq-on-one-linux-host) · [USRP setup](#usrp-b200-and-x310) · [License](#license-and-attribution)

## 5G NR support in srsUE

Each example uses a single time division duplex (TDD) carrier. The synchronization signal block (SSB) and the common grid use the same subcarrier spacing (SCS) in the tested OCUDU configurations.

| Band and example carrier | SSB and common SCS | Channel bandwidths tested over ZeroMQ (MHz) | Configuration files |
| --- | --- | --- | --- |
| [srsUE n78](#srsue-n78-configuration-for-35-ghz) · 3.5 GHz | 30 kHz | 10, 15, 20, 25, 30, 40, 50, 60, 70, 80, 90, 100 | [n78 gNB and UE pairs](https://github.com/WINGS-UHM/O-RAN/tree/main/configs/n78) |
| [srsUE n257](#srsue-n257-configuration-for-28-ghz-mmwave) · 28 GHz | 120 kHz | 50, 100, 200, 400 | [n257 gNB and UE pairs](https://github.com/WINGS-UHM/O-RAN/tree/main/configs/n257) |

In all 16 tests, srsUE established an IPv4 PDU session and exchanged traffic in both directions. The tests used virtual TUN endpoints and a radio sample clock that could run slower than wall time. Real-time throughput and over-the-air operation still need hardware validation.

<a id="run-the-n78-example"></a>

## srsUE n78 configuration for 3.5 GHz

The **20 MHz n78** example uses NR-ARFCN `636666` (3549.99 MHz), SSB ARFCN `636384` and 30 kHz SCS. The grid has 51 physical resource blocks (PRBs) at a sample rate of 23.04 MS/s. The UE reads the TDD pattern and random access settings from the cell.

The [srsUE n78 guide](srsue/n78-sa.md) includes the UE configuration, PRB counts, sample rates and test commands. The paired OCUDU examples use 30 kHz throughout. Separate UE software tests cover 15 kHz initial access with a 30 kHz SSB and [RRC activation of a 60 kHz data bandwidth part](srsue/n78-sa.md#activating-a-60-khz-bwp) after the UE connects.

<a id="fr2-support-for-band-n257"></a>

## srsUE n257 configuration for 28 GHz mmWave

The **50 MHz n257** example uses NR-ARFCN `2079163` (27,999.84 MHz), a 120 kHz Case D SSB and 120 kHz common SCS. The grid has 32 PRBs at 61.44 MS/s. The gNB exported uplink channel estimates at all four tested FR2 bandwidths.

The [srsUE n257 guide](srsue/n257-sa.md) covers cell search, sample rates, PRACH settings and tests for 50, 100, 200 and 400 MHz channels. For external mmWave converters, [`dl_freq_Hz` and `ul_freq_Hz`](srsue/n257-sa.md#frequency-overrides-for-external-converters) let you tune the receiver and transmitter independently while retaining the n257 NR-ARFCN.

## Install on Ubuntu

These commands build the fork from source on Ubuntu 22.04 or 24.04 with the ZeroMQ radio driver. The [upstream installation guide](https://docs.srsran.com/projects/4g/en/latest/general/source/1_installation.html) covers additional platforms and radio drivers.

```sh
sudo apt-get update
sudo apt-get install -y git build-essential cmake pkg-config iproute2 \
  libfftw3-dev libmbedtls-dev libboost-program-options-dev libboost-system-dev \
  libconfig++-dev libsctp-dev libpcsclite-dev libzmq3-dev
```

For USRP hardware, install UHD before configuring the build.

```sh
sudo apt-get install -y libuhd-dev uhd-host
```

For live constellation plots, install [srsGUI](https://github.com/srsran/srsGUI) before running CMake, then set `enable = true` under `[gui]` in your UE configuration.

### Build, test and install

```sh
git clone https://github.com/WINGS-UHM/srsRAN_4G.git
cd srsRAN_4G
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DENABLE_ZEROMQ=ON -DENABLE_WERROR=OFF
cmake --build build --parallel 4
ctest --test-dir build --output-on-failure
sudo cmake --install build
sudo ldconfig
srsran_install_configs.sh user
srsue --version
```

Check the CMake output for `Found libZEROMQ` and `Building with srsUE`. The configuration installer copies the [UE example](srsue/ue.conf.example) and other defaults to `~/.config/srsran/`. It skips existing files. Use a matching n78 or n257 profile for 5G SA.

## Run srsUE with an OCUDU gNB and Open5GS

Install the gNB and 5G core separately. The [WINGS-UHM O-RAN profiles](https://github.com/WINGS-UHM/O-RAN/tree/main/configs) use PLMN `00101`, TAC 7, PCI 1 and APN `srsapn`. Check the AMF addresses and subscriber settings against your core. Use the published credentials only on an isolated test network.

### ZeroMQ on one Linux host

Start the 5G core. From the parent directory of `srsRAN_4G`, clone the profiles and create the UE network namespace once.

```sh
git clone --depth 1 https://github.com/WINGS-UHM/O-RAN.git
cd O-RAN/configs
sudo ip netns add ue1   # Skip this line if ue1 already exists.
```

Choose one row and run both commands from `O-RAN/configs` in separate terminals. Start the gNB first and wait for it to connect to the AMF before launching srsUE.

| 5G SA cell | gNB terminal | UE terminal |
| --- | --- | --- |
| n78 · 20 MHz | `gnb -c gnb_n78_zmq.yml` | `sudo srsue ue_n78_zmq.conf` |
| n257 · 50 MHz | `gnb -c gnb_n257_zmq.yml` | `sudo srsue ue_n257_zmq.conf` |

Look for `RRC Connected` and `PDU Session Establishment successful` in the UE terminal. Check the assigned address from another terminal with `sudo ip netns exec ue1 ip addr show tun_srsue`.

### USRP B200 and X310

The [UHD setup guide](https://github.com/WINGS-UHM/O-RAN/tree/main/configs#uhd-timing-and-gain) links to the 20 MHz n78 and 50 MHz n257 profiles for a USRP B200 UE and X310 gNB. In those bandwidth-specific files, switch both ends from ZeroMQ to the commented UHD settings. Check device selection, gains, the shared 10 MHz clock and 1 PPS timing. The n257 setup also requires external up/down converters.

### Uplink sensing with 5G NR

For integrated sensing and communication (ISAC), the examples use the uplink-heavy `DDSUUUUUUU` TDD pattern. It repeats twice per 10 ms frame on n78 (14 full uplink slots) and eight times on [n257](https://github.com/WINGS-UHM/O-RAN/tree/main/configs#n257-tdd-frame) (56 full uplink slots). The gNB publishes channel estimates when srsUE transmits on PUSCH.

The optional [srsUE uplink load generator](srsue/data-sim.md) requests scheduled PUSCH transmissions without an iperf client. In `[rat.nr]`, set `data_sim = 25` and `data_sim_mode = adaptive` to target 25% of uplink PRB-symbols while keeping real IP traffic enabled. The default `data_sim = 0` leaves normal traffic unchanged.

![n78 TDD frame with uplink slots 3–9 and 13–19 and special slots 2 and 12](https://raw.githubusercontent.com/WINGS-UHM/O-RAN/main/outputs/n78-tdd-frame.svg)

## srsRAN 4G components

The LTE suite includes the [srsUE user equipment](srsue/), [srsENB base station](srsenb/) and [srsEPC core network](srsepc/). This fork also adds NR PDSCH constellation plots through [srsGUI](https://github.com/srsran/srsGUI) and external PPS synchronization for single-channel UHD devices.

## License and attribution

Original srsRAN 4G software © 2013–2026 Software Radio Systems Limited. See the [upstream project](https://github.com/srsran/srsRAN_4G) and [srsRAN 4G documentation](https://docs.srsran.com/projects/4g/).

WINGS-UHM modified [srsUE](srsue/src/) to add NR plotting, single-channel PPS support and 5G SA operation on n78 and n257. The lab merged n78 support into `master` on 11 December 2026 and n257 support on 12 December 2026.

This fork is distributed under the [GNU Affero General Public License v3.0 or later](LICENSE) (`AGPL-3.0-or-later`). The [source code](./), [copyright notices](COPYRIGHTS.txt) and [third-party licenses](LICENSES/) are available in this repository.

