# Scheduled uplink load with `isacue`

Use `data_sim` to keep PUSCH active for uplink sensing or to give a scheduler a repeatable background load. The gNB sees buffer status reports (BSRs), grants resources and decodes normal NR transport blocks. The simulated bytes are MAC padding. They produce uplink channel estimates without sending dummy IP packets to the core.

## Quick start

[Build both UE executables](../README.md#build-test-and-install) from this branch. Start with a working single-carrier NR SA profile. Add the three settings below to the existing `[rat.nr]` section of the [UE configuration](ue.conf.example).

```ini
[rat.nr]
data_sim = 25
data_sim_mode = adaptive
data_sim_seed = 42
```

Keep `rat.eutra.nof_carriers = 0` and `rat.nr.nof_carriers = 1`. Run `isacue` to apply these settings. You can also pass them on the command line with the [n78 ZeroMQ profile](https://github.com/WINGS-UHM/O-RAN/tree/main/configs).

```sh
sudo isacue ue_n78_zmq.conf --rat.nr.data_sim=25 --rat.nr.data_sim_mode=adaptive
```

`isacue` starts requesting load once it has registered, established a PDU session and configured the corresponding data radio bearer. It uses the first established session. It still needs a working core and UE gateway. You can leave iperf stopped in all three modes.

For a baseline run, start `srsue` with the same file. It ignores all three simulation options in the file and on the command line, even for an exclusive profile. A nonzero target produces one notice. The UE forwards normal uplink traffic and leaves the encoder cache disabled.

## Choose a mode

`data_sim` accepts integer percentages from 0 to 100. **The default is 0**, which disables the generator and its reports. Omitting all three options has the same effect. The optional unsigned 32-bit `data_sim_seed` defaults to 42 and controls the repeatable padding bytes.

| Mode when enabled | What the UE requests | What happens to uplink IP traffic |
| --- | --- | --- |
| `exclusive` (default) | Simulated load at the target | The UE discards new gateway packets on the selected bearer and counts them in `dropped_sdus`. |
| `adaptive` | A baseline that includes real traffic | Real packets take priority. Padding fills the remaining demand. Real traffic can exceed the target. |
| `additive` | Simulated demand in addition to real traffic | Real packets take priority. Only the padding share of a mixed grant counts toward the simulated target. |

For example, at a 25% target with real traffic consuming about 10% of the uplink grid, adaptive mode aims for 25% total and additive mode aims for about 35% total. Both request 25% when idle. The scheduler and available capacity determine the actual allocation.

**Use adaptive or additive for iperf, ping and interactive sessions.** Exclusive mode also drops uplink TCP acknowledgements on the selected bearer. Downlink reception, signalling, RLC control and HARQ retransmissions remain enabled.

## How the target works

The unit is one physical resource block for one OFDM symbol, called a PRB-symbol. Each millisecond the UE sums the uplink symbols in the active carrier's slots and multiplies by the number of PRBs. It uses the configured TDD patterns, including partial uplink slots, or the whole uplink grid for FDD.

For [n78 at 20 MHz](n78-sa.md), 51 PRBs and 14 full uplink slots per 10 ms frame give `51 × 14 × 14 = 9,996` uplink PRB-symbols. A 25% target requests 2,499 PRB-symbols per frame on average. Narrow allocations across many slots and wide allocations across fewer slots can use the same share.

- From 1 to 99%, the UE accumulates the target share and charges each scheduled PUSCH allocation, including retransmissions. It converts the balance to a BSR byte estimate using the observed transport block sizes. It bounds the balance to limit catch-up bursts after scheduling gaps.
- At 100%, the UE continuously reports a backlog. Other UEs, PRACH, control channels, grant sizes and scheduler limits can all reduce the actual share.
- The percentage describes offered load. It cannot reserve resources, specify a per-slice quota, guarantee a packet rate or set CSI sampling times. When using several UEs, each computes its target against its own configured grid.

The UE builds each new MAC PDU with its control elements and queued RLC data first. It fills the remaining padding from a seeded byte sequence. Each PHY worker caches four recent encodings of blocks with simulated padding and no RLC payload. It can reuse LDPC code blocks only when the complete transport block, size, base graph and soft buffer match. A changed BSR, a different block size or real RLC data can require fresh encoding.

HARQ retains the original MAC PDU for retransmissions, even if the worker evicts the cached encoding. Rate matching, UCI multiplexing, modulation and waveform generation still follow each grant. The cache is allocated only when `data_sim` is enabled.

## Startup estimate and counters

When the bearer first becomes active, the UE prints one summary on the terminal. For the 20 MHz n78 profile at full load it reads

```text
[INFO] [UE-DATA] mode = exclusive, target = 100%, estimated = 51.65 Mbps
```

`estimated` is the requested UL-SCH rate on the configured grid. It uses the target percentage, carrier width, subcarrier spacing and available uplink symbols. The calculation assumes one layer, 64-QAM, a code rate of 948/1024 and 36 DM-RS resource elements per PRB in a full slot. Partial slots contribute in proportion to their uplink symbols. The scheduler, channel conditions and retransmissions determine the actual rate. Simulated padding contributes no IP throughput.

To record detailed counters, set `mac_level = info` under `[log]` and choose a log file. The UE writes a report every second of active **radio time**. A ZeroMQ simulation can run slower than wall time. Repeated subframes do not add demand. If radio time jumps after resynchronization, the UE starts a fresh accounting interval. This sample is from a steady 20 MHz n78 run.

```text
NR data_sim mode=exclusive target=100% granted=95.4% slots=1400/1400 avg_prb=48.7 retx=0 padding=6170400 B rlc=0 B dropped_sdus=0 cache_hits=1400 cache_misses=0 encode_us=91.5 interval=1000 ms
```

| Field | Meaning |
| --- | --- |
| `granted` | Scheduled PUSCH PRB-symbols divided by configured uplink PRB-symbols, including real traffic and retransmissions |
| `slots`, `avg_prb` | PUSCH transmissions over eligible uplink slots, and mean allocation size in PRBs |
| `retx` | HARQ retransmission grants |
| `padding`, `rlc` | Padding payload and RLC bytes in new blocks. RLC can include signalling and status reports. |
| `dropped_sdus` | Gateway packets deliberately suppressed in exclusive mode |
| `cache_hits`, `cache_misses` | Reused and freshly encoded cache-eligible blocks. Blocks carrying real RLC data bypass the cache. |
| `encode_us` | Mean time in the UE PUSCH encoder, in microseconds per successful call |

For sensing, compare these numbers with the gNB's PUSCH CRC results and timestamps from the CSI tap. A grant alone cannot confirm successful reception. Check UHD underflows and late transmissions separately on hardware. Only real user traffic contributes to measured IP throughput.

## Validation

The lab used ZeroMQ with OCUDU and Open5GS, virtual TUN endpoints, one carrier and one layer per UE. Tests covered n78 at 30 kHz, [n257](n257-sa.md) at 120 kHz and n3 FDD at 15 kHz. Hardware timing and over-the-air performance require separate measurements.

**For 10 MHz n78**, leave the gNB's `cell_cfg.pucch` block unset. The tested OCUDU version selects narrow-band defaults automatically. Setting only `nof_cell_csi_res` to 1 prevents that selection and the gNB rejects the configuration before cell startup.

Two UEs running the generator also shared one 20 MHz n78 cell. The table shows mean granted PRB-symbol shares over three steady one-second intervals. Each UE had a separate subscriber identity and PDU session.

| Mode | UE 1 target | UE 2 target | UE 1 granted | UE 2 granted |
| --- | ---: | ---: | ---: | ---: |
| Adaptive | 25% | 25% | 25.0% | 25.0% |
| Adaptive | 20% | 40% | 20.0% | 40.0% |
| Exclusive | 100% | 100% | 47.3% | 47.3% |

These results reflect the scheduler and TDD pattern in this test. In a separate single-UE test, brief simulated uplink outages exercised HARQ with repeated RV 0 and with the redundancy version sequence `[0, 2, 3, 1]`. All affected transport blocks recovered.

After [building the project](../README.md#build-test-and-install), run the focused tests from the repository root.

```sh
ctest --test-dir build -j"$(nproc)" --output-on-failure \
  -R '^(ue_data_sim_.*|(data_sim_nr|ulsch_nr_cache|nr_ulsch_cache|mac_pdu_nr|mac_nr|proc_bsr_nr|proc_sr_nr|proc_ra_nr|nas_5g)_test)$'
```
