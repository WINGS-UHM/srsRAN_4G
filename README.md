# srsUE and `isacue` for 5G SA uplink sensing and scheduler tests

> **Work in progress** · The load generator is off by default. The latest recovery changes still need over-the-air validation on a USRP B200.

**The `data_sim` branch builds two UE executables that share one configuration format and the same LTE and 5G NR stack.** Both retain the [n78 (FR1)](srsue/n78-sa.md) and [n257 (FR2)](srsue/n257-sa.md) Standalone support from WINGS-UHM Lab's `master` branch.

| Executable | When to use it | Behavior with a shared UE profile |
| --- | --- | --- |
| `srsue` | Normal IP traffic, including ping and iperf | Ignores `data_sim`, `data_sim_mode` and `data_sim_seed`. A nonzero target produces one startup notice. |
| `isacue` | Integrated sensing and communication (ISAC) or scheduler tests | Applies the simulation settings on a single NR SA carrier. With `data_sim` omitted or set to 0, traffic flows normally. |

If you previously used `srsue` to generate uplink load on this branch, **switch the command to `isacue` and keep your existing config**. The gNB can collect channel estimates from the scheduled uplink transmissions even when no application is sending traffic.

[Choose a mode](#choose-an-uplink-mode) · [Encoder cache measurements](#n78-encoder-cache-measurements) · [Build](#install-on-ubuntu) · [Run over ZeroMQ](#zeromq-on-one-linux-host) · [Detailed guide](srsue/data-sim.md)

## What this branch adds

- **NR Doppler on ZeroMQ and UHD.** Both executables can apply a [phase-continuous Doppler shift](srsue/nr-doppler.md) to the uplink, downlink or both. Choose constant frequency, sinusoidal motion, a high-speed train or a CSV trace. The effect is off by default and works independently of `data_sim`. [Compare 2 Hz and 5 Hz motion in uplink CSI](srsue/nr-doppler.md#compare-2-hz-and-5-hz-motion).
- **Scheduled uplink load.** After the UE establishes a PDU session and configures its data bearer, it reports demand to the gNB. The gNB schedules the physical uplink shared channel (PUSCH). The UE fills available space with repeatable MAC padding, so the gNB can estimate the channel without forwarding dummy IP packets to the core.
- **LDPC encoder cache.** Each PHY worker [caches four recent encodings](srsue/hdr/phy/nr/ulsch_cache.h) for simulated blocks carrying no RLC data. The [encoder](lib/src/phy/phch/sch_nr.c) checks the complete block and coding parameters before reuse. Rate matching, modulation and waveform generation still run for every transmission.
- **Recovery after interruptions.** After a confirmed loss of synchronization, [uplink HARQ](srsue/src/stack/mac_nr/ul_harq_nr.cc) can replace a stale block when the gNB requests a different size. Valid retries keep their original bytes. An [optional UHD setting](#usrp-b200-and-x310) also shortens recovery from transmit faults.

## Choose an uplink mode

For a sensing run with continuous demand, add these settings to the existing `[rat.nr]` section of a working **single-carrier NR Standalone** [UE config](srsue/ue.conf.example) and run it with `isacue`.

```ini
[rat.nr]
data_sim = 100
data_sim_mode = exclusive
data_sim_seed = 42
```

`data_sim` accepts integers from 0 to 100. **Set it to 0 for normal IP traffic.** A positive value targets a share of the available uplink grid, measured in physical resource blocks × OFDM symbols (PRB-symbols). At 100% the UE continually reports a backlog. The scheduler controls the actual allocation. The optional seed makes the padding reproducible.

| Mode | Treatment of real uplink traffic | Example with a 25% target and 10% real demand |
| --- | --- | --- |
| `exclusive` (default) | **Drops new uplink IP packets** on the selected bearer, including TCP acknowledgments | 25% simulated |
| `adaptive` | Prioritizes real traffic and fills the gap to the target | 10% real + 15% simulated |
| `additive` | Requests simulated load on top of real traffic | 10% real + 25% simulated |

For ping or iperf alongside sensing, choose `adaptive` or `additive`. Both generate load even when applications are idle. Real traffic can exceed the adaptive target. The [load generator guide](srsue/data-sim.md) covers timing, counters and two-UE experiments.

## n78 encoder cache measurements

Before the executable split, the lab measured the `exclusive` mode now available in `isacue`. One UE connected to an [OpenISAC-Edge gNB based on OCUDU](https://github.com/OpenISAC-Edge/OpenISAC-Edge) and [Open5GS](https://open5gs.org/) over ZeroMQ. The cell used **20 MHz, 30 kHz SCS, 51 PRBs and one layer**. The `DDSUUUUUUU` TDD pattern provided 1,400 full uplink slots per second.

| Target | Granted grid share | PUSCH slots/s | MAC padding (Mb/s) | Cache hit rate | Mean µs/encode | Encoder ms/s |
| ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 100% | 95.4% | 1,400 | 49.36 | 100.0% | 92.2 | 129.1 |
| 95% | 95.1% | 1,400 | 49.18 | 90.3% | 97.0 | 135.8 |
| 90% | 90.0% | 1,377 | 46.59 | 75.0% | 101.6 | 139.9 |
| 80% | 80.0% | 1,252 | 41.39 | 71.0% | 99.6 | 124.7 |
| 50% | 50.0% | 850 | 25.94 | 48.7% | 105.2 | 89.4 |

**The 100% run used about 2.62 ms of encoder time per megabit of padding, compared with 3.45 ms at 50%.** At full demand, recurring grants produced identical blocks that the encoder could reuse. At lower targets, changing buffer status reports and block sizes caused more cache misses. The 50% run still used less total encoder time per second.

Each row averages three steady one-second intervals from one run per target on commit `15b78aaeb`. The hit rate covers eligible blocks only. Encoder ms/s sums PUSCH encoding time across workers per second of radio time and excludes radio I/O. Workers can overlap, and ZeroMQ can run slower than real time. MAC padding contributes **zero IP throughput**.

## Install on Ubuntu

Install the build dependencies and ZeroMQ on Ubuntu 22.04 or 24.04. For USRP hardware, also install `libuhd-dev` and `uhd-host` before configuring CMake.

```sh
sudo apt-get update
sudo apt-get install -y git build-essential cmake pkg-config iproute2 \
  libfftw3-dev libmbedtls-dev libboost-program-options-dev libboost-system-dev \
  libconfig++-dev libsctp-dev libpcsclite-dev libzmq3-dev
```

### Build, test and install

Clone **`data_sim`** explicitly. The examples below use the local build so you can keep an existing installation of `master`.

```sh
git clone --branch data_sim https://github.com/WINGS-UHM/srsRAN_4G.git
cd srsRAN_4G
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DENABLE_ZEROMQ=ON -DENABLE_WERROR=OFF
cmake --build build --parallel "$(nproc)"
ctest --test-dir build --parallel "$(nproc)" --output-on-failure
./build/srsue/src/srsue --version
./build/srsue/src/isacue --help | grep data_sim
```

To install both executables system-wide, run `sudo cmake --install build` followed by `sudo ldconfig`. The [upstream installation guide](https://docs.srsran.com/projects/4g/en/latest/general/source/1_installation.html) covers other platforms and radio drivers.

## ZeroMQ on one Linux host

Install the gNB and core separately. Start Open5GS with a subscriber matching the [WINGS-UHM lab profiles](https://github.com/WINGS-UHM/O-RAN/tree/main/configs). Check the AMF addresses, PLMN `00101`, TAC `7` and APN `srsapn`. Use the example subscriber only on an isolated test network.

From the `srsRAN_4G` root, clone the profiles alongside the source tree and create the UE namespace once.

```sh
git clone --depth 1 https://github.com/WINGS-UHM/O-RAN.git ../O-RAN
sudo ip netns add ue1  # Skip if ue1 already exists.
```

In the first terminal, start the n78 gNB and wait for it to connect to the AMF.

```sh
gnb -c ../O-RAN/configs/gnb_n78_zmq.yml
```

In a second terminal, choose one UE command from the repository root. For normal IP traffic, start `srsue` with the n78 profile.

```sh
sudo ./build/srsue/src/srsue ../O-RAN/configs/ue_n78_zmq.conf
```

For a sensing run with continuous uplink demand, use the same profile with `isacue`.

```sh
sudo ./build/srsue/src/isacue ../O-RAN/configs/ue_n78_zmq.conf \
  --rat.nr.data_sim=100 --rat.nr.data_sim_mode=exclusive --log.mac_level=info
```

After `PDU Session Establishment successful`, `isacue` prints a one-time estimate for this cell.

```text
[INFO] [UE-DATA] mode = exclusive, target = 100%, estimated = 51.65 Mbps
```

Check `granted`, `cache_hits`, `cache_misses` and `encode_us` in `/tmp/ue_n78_zmq.log`. For sensing, compare the gNB's PUSCH decode results with timestamps from the [channel state information (CSI) capture](https://github.com/WINGS-UHM/O-RAN/tree/main/configs#capture-uplink-csi).

### Other band profiles

| Band | Example | SSB and common SCS | Configuration |
| --- | --- | --- | --- |
| n3 FDD | 20 MHz | 15 kHz | [UHD pair](https://github.com/WINGS-UHM/O-RAN/tree/main/configs/n3) |
| [n78 TDD](srsue/n78-sa.md) | 20 MHz at 3.5 GHz | 30 kHz | [n78 profiles](https://github.com/WINGS-UHM/O-RAN/tree/main/configs/n78) |
| [n257 TDD](srsue/n257-sa.md) | 50 MHz at 28 GHz | 120 kHz | [n257 profiles](https://github.com/WINGS-UHM/O-RAN/tree/main/configs/n257) |

For n257 over ZeroMQ, substitute `gnb_n257_zmq.yml` and `ue_n257_zmq.conf` in the gNB and UE commands above.

### USRP B200 and X310

The [UHD profiles](https://github.com/WINGS-UHM/O-RAN/tree/main/configs#uhd-timing-and-gain) pair a B200 UE with an X310 gNB. For n78, select the commented UHD settings on both ends and check gains, the shared 10 MHz reference and 1 PPS timing. For n257, review [sample rates and frequency overrides](srsue/n257-sa.md#frequency-overrides-for-external-converters) before choosing hardware and external converters.

To try faster TX recovery, append `,tx_recovery=fast` to the UE's UHD `device_args`. This preserves queued RX samples during TX-only faults and limits the wait for a missing end-of-burst acknowledgment to 10 ms of radio time. Omit the option for the default behavior. The fast path has been tested with simulated UHD events. B200 over-the-air validation is pending.

## License and attribution

Original srsRAN 4G software © 2013–2026 Software Radio Systems Limited. See the [upstream project](https://github.com/srsran/srsRAN_4G) and [documentation](https://docs.srsran.com/projects/4g/).

WINGS-UHM Lab extended [srsUE](srsue/) with NR plotting, single-channel PPS synchronization, n78 and n257 standalone operation, and the uplink load generator on this branch. The LTE suite also includes [srsENB](srsenb/) and [srsEPC](srsepc/).

This fork added uplink and downlink Doppler emulation for NR SA on 2026-12-25.

This fork is distributed under the [GNU Affero General Public License v3.0 or later](LICENSE) (`AGPL-3.0-or-later`). See the [copyright notices](COPYRIGHTS.txt) and [third-party licenses](LICENSES/).
