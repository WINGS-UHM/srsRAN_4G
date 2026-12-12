# srsRAN 4G with srsUE for 5G NR Standalone on n78 and n257

The **WINGS-UHM Lab** extended **srsUE** to connect to **5G NR Standalone (SA) cells on n78 (FR1) and n257 (FR2)** using time division duplexing (TDD). This research fork builds on [srsRAN 4G](https://github.com/srsran/srsRAN_4G), the open-source software-defined radio suite from Software Radio Systems (SRS).

Run srsUE on Linux with a ZeroMQ virtual radio to exchange IP traffic with an OCUDU gNB and Open5GS. For integrated sensing and communication (ISAC) experiments, the lab provides an uplink-heavy TDD example and UHD profiles for a USRP B200 UE and X310 gNB.

[Install on Ubuntu](#install-on-ubuntu) · [Run the n78 example](#run-the-n78-example) · [Run n257 at 28 GHz over ZeroMQ](#fr2-support-for-band-n257) · [Carrier grids and tests](srsue/n257-sa.md) · [License](#license-and-attribution)

## 5G NR support in srsUE

The n78 implementation supports a single TDD carrier and a 30 kHz synchronization signal block (SSB). The UE reads the TDD pattern and random access configuration from the cell.

| Subcarrier spacing | Use on n78 | Verification |
| --- | --- | --- |
| 30 kHz | Initial access and data | PDU session setup and bidirectional IP traffic over ZeroMQ at 12 channel widths from 10 to 100 MHz |
| 15 kHz | Initial access and data with a 30 kHz SSB | Software channel tests |
| 60 kHz | Paired downlink and uplink data bandwidth parts (BWPs) activated by RRC after initial access | Software channel and reconfiguration tests |

See the [n78 configuration and test guide](srsue/n78-sa.md) for the supported channel widths, sample rates, BWP switching limits and focused test commands. The USRP profiles still need over-the-air validation.

The fork also adds **NR PDSCH constellation plots** through [srsGUI](https://github.com/srsran/srsGUI) and **external PPS synchronization** for single-channel UHD devices. For 4G LTE, the suite includes the [srsUE user equipment](srsue), [srsENB base station](srsenb) and [srsEPC core network](srsepc).

## FR2 support for band n257

srsUE supports a single **n257 TDD carrier** with a **120 kHz Case D SSB and 120 kHz common subcarrier spacing**. ZeroMQ integration tests paired 50, 100, 200 and 400 MHz cells with the OpenISAC-Edge gNB and Open5GS. All four widths completed registration, established an IPv4 PDU session, exchanged bidirectional IP traffic and produced PUSCH channel estimates for sensing.

The [50 MHz example](https://github.com/WINGS-UHM/O-RAN/tree/main/configs#n257-tdd-frame) uses NR-ARFCN 2079163 (27,999.84 MHz), 32 PRBs and 61.44 MS/s. It offers **56 full uplink slots per 10 ms frame**. After [building this branch](#install-on-ubuntu) and starting the core, use two terminals in `O-RAN/configs` with the same `ue1` namespace as the [n78 setup](#zeromq-on-one-linux-host).

| gNB | UE |
| --- | --- |
| `gnb -c gnb_n257_zmq.yml` | `sudo srsue ue_n257_zmq.conf` |

The [n257 guide](srsue/n257-sa.md) covers wider grids, cell search, testing and independent `[rf]` tuning overrides for external mmWave converters. The ZeroMQ tests used virtual TUN endpoints and sample-paced I/Q. Real-time throughput and over-the-air performance remain unverified.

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
git clone --branch 5g_ue_support https://github.com/WINGS-UHM/srsRAN_4G.git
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

## Run the n78 example

The [WINGS-UHM O-RAN testbed](https://github.com/WINGS-UHM/O-RAN/tree/main/configs) pairs this UE with the [OpenISAC-Edge fork of OCUDU](https://github.com/OpenISAC-Edge/OpenISAC-Edge) and [Open5GS](https://open5gs.org/). Install the gNB and 5G core separately. Check the gNB's AMF addresses, PLMN and TAC against your core configuration. Use the published subscriber credentials only on an isolated test network.

| Parameter | Lab configuration |
| --- | --- |
| Carrier | n78 at 3549.99 MHz, NR-ARFCN 636666, SSB ARFCN 636384 |
| Grid | 20 MHz, 30 kHz SCS, 51 PRBs, 23.04 MS/s |
| Cell | PLMN `00101`, TAC 7, PCI 1 |
| Data session | APN `srsapn`, IPv4, network namespace `ue1` |
| Uplink sensing | 14 full uplink slots per 10 ms frame |

The gNB repeats the `DDSUUUUUUU` pattern every 5 ms. srsUE learns the split from SIB1. The gNB publishes channel estimates when the UE sends uplink data on PUSCH.

![n78 TDD frame with uplink slots 3–9 and 13–19 and special slots 2 and 12](https://raw.githubusercontent.com/WINGS-UHM/O-RAN/main/outputs/n78-tdd-frame.svg)

### ZeroMQ on one Linux host

Start the 5G core. In the gNB terminal, clone the profiles from the parent directory of `srsRAN_4G`.

```sh
git clone --depth 1 https://github.com/WINGS-UHM/O-RAN.git
cd O-RAN/configs
gnb -c gnb_n78_zmq.yml
```

Once the gNB connects to the AMF, open a second terminal in `O-RAN/configs`. Create the `ue1` network namespace once if it is missing, then launch the UE.

```sh
sudo ip netns add ue1   # Skip this line if ue1 already exists.
sudo srsue ue_n78_zmq.conf
```

Look for `RRC Connected` and `PDU Session Establishment successful` in the UE terminal. Check the assigned address from another terminal with `sudo ip netns exec ue1 ip addr show tun_srsue`.

### USRP B200 and X310

The [UHD setup guide](https://github.com/WINGS-UHM/O-RAN/tree/main/configs#uhd-timing-and-gain) covers the shared 10 MHz reference and 1 PPS connections. Use `gnb_n78_uhd_x310.yml` on the gNB and `ue_n78_uhd_b200.conf` on the UE. Review device selection and gains for your RF path before transmitting.

## License and attribution

Original srsRAN 4G software © 2013–2026 Software Radio Systems Limited. See the [upstream project](https://github.com/srsran/srsRAN_4G) and [srsRAN 4G documentation](https://docs.srsran.com/projects/4g/).

WINGS-UHM modified srsUE in 2026 to add NR plotting, single-channel PPS support and SA operation on n78 and n257. The [n78 changes](https://github.com/WINGS-UHM/srsRAN_4G/commit/1ae3f13350ef4d2185a2f593a6e84a4f8f3c9684) were merged on 11 December 2026.

This fork is distributed under the [GNU Affero General Public License v3.0 or later](LICENSE) (`AGPL-3.0-or-later`). The [source code for this fork](https://github.com/WINGS-UHM/srsRAN_4G), [copyright notices](COPYRIGHTS.txt) and [third-party licenses](LICENSES) are available in this repository.

