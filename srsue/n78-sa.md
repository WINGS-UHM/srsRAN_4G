# NR standalone on band n78

srsUE can acquire a single n78 TDD cell with a 30 kHz synchronization signal block (SSB).
The initial downlink and uplink use 15 or 30 kHz common subcarrier spacing (SCS).
After access, the gNB can use RRC to activate a paired 60 kHz bandwidth part (BWP).

The [n78 channel bandwidth table in TS 38.101-1](https://www.etsi.org/deliver/etsi_ts/138100_138199/13810101/18.08.00_60/ts_13810101v180800p.pdf#page=63)
covers 15, 30 and 60 kHz. The [FR1 MIB in TS 38.331](https://www.etsi.org/deliver/etsi_ts/138300_138399/138331/15.15.00_60/ts_138331v151500p.pdf#page=142)
signals 15 or 30 kHz for initial access. A 120 kHz grid is outside the n78 profile.

## Configure the UE

Merge the following sections into a copy of `srsue/ue.conf.example` for the 20 MHz cell at NR-ARFCN 636666.
Use the radio device and USIM credentials for your own test network. The example only sets radio access parameters.

```ini
[rat.eutra]
nof_carriers = 0

[rat.nr]
nof_carriers = 1
bands = 78
dl_nr_arfcn = 636666
channel_bandwidth_mhz = 20
scs = 30
ssb_scs = 30
```

- The default SSB search checks the n78 synchronization raster inside the configured carrier.
  To use the known SSB for this example, set `ssb_nr_arfcn = 636384` under `[rat.nr]`.
  A value of zero enables the search again.
- The UE reads PCI, PLMN, TAC, TDD patterns and random access settings from the cell.
  The example was exercised with PCI 1, PLMN 00101 and TAC 7.
- For n78 SA, specifying the channel width in MHz defaults the common SCS to 30 kHz.
  The earlier `nof_prb` setting is also accepted. If both are set, they must describe the same width.
  Set `scs` explicitly when a PRB count has more than one interpretation.
- The UE derives `max_nof_prb` and `[rf]` `srate` when omitted. An explicit `srate` is in samples per second.
  The RF clock stays fixed when RRC changes the BWP. For ZeroMQ, match the sample rate at both endpoints.
  On hardware the selected rate must be supported by the radio and sustainable on the host.

## Carrier grids

The table lists full carrier sizes in PRBs. A dedicated BWP can use a smaller interval within its SCS-specific carrier.
The last column assumes the default FFT size selection at 30 kHz common SCS.

| Channel width (MHz) | 15 kHz | 30 kHz | 60 kHz | 30 kHz rate (MS/s) |
| ---: | ---: | ---: | ---: | ---: |
| 10 | 52 | 24 | 11 | 15.36 |
| 15 | 79 | 38 | 18 | 15.36 |
| 20 | 106 | 51 | 24 | 23.04 |
| 25 | 133 | 65 | 31 | 30.72 |
| 30 | 160 | 78 | 38 | 30.72 |
| 40 | 216 | 106 | 51 | 46.08 |
| 50 | 270 | 133 | 65 | 61.44 |
| 60 | — | 162 | 79 | 61.44 |
| 70 | — | 189 | 93 | 92.16 |
| 80 | — | 217 | 107 | 92.16 |
| 90 | — | 245 | 121 | 92.16 |
| 100 | — | 273 | 135 | 122.88 |

## Activating a 60 kHz BWP

Keep the common SCS at 15 or 30 kHz. The gNB must provide the 60 kHz SCS-specific carrier in both SIB1 frequency
lists and configure the additional DL and UL BWPs in `ServingCellConfig`. Each pair needs the same BWP ID,
subcarrier spacing, normal cyclic prefix and resource interval. The UE uses the
[BWP location and bandwidth definition in TS 38.331](https://www.etsi.org/deliver/etsi_ts/138300_138399/138331/17.01.00_60/ts_138331v170100p.pdf#page=492)
to place the grid relative to Point A.

Use `firstActiveDownlinkBWP-Id` and `firstActiveUplinkBWP-Id` to select a configured pair.
The data BWP needs dedicated PDCCH, PDSCH, PUCCH and PUSCH configuration. The UE retains the initial BWP for return
to ID 0. Initial access and random access use the initial BWP. The implementation handles one active pair
and RRC-directed changes. DCI-triggered switching, inactivity-timer switching, extended CP and carrier aggregation
are outside this prototype.

For example, with 51 PRBs at 30 kHz and 24 PRBs at 60 kHz starting at CRB 0, the data grid is centred nine
60 kHz subcarriers below the RF centre. At 23.04 MS/s the FFT changes from 768 to 384 samples.
The 60 kHz slots alternate between 5766 and 5754 samples. All four slots together occupy one millisecond.
With 15 kHz initial access, switching to 60 kHz can require a half-subcarrier shift. At CRB 0, the
15 MHz and 25 MHz grids use offsets of −10.5 and −13.5 subcarriers respectively.

For scheduling, allow the UE's processing lead of 4, 3 or 5 slots for 15, 30 or 60 kHz respectively.
The 60 kHz tests use K1 and K2 of eight slots.

## Verification and limits

From a configured build with tests enabled, run the focused checks from the repository root.

```sh
cmake --build build --target srsue ue_rrc_nr_test ofdm_nr_test ssb_decode_test \
  prach_nr_tdd_test prach_nr_b4_test nr_sa_uplink_timing_test proc_ra_nr_test rrc_nr_utils_test
ctest --test-dir build --output-on-failure \
  -R 'ue_n78_|ue_rrc_nr_tdd_|ofdm_nr_test|ssb_decode_n78_mixed_scs|prach_nr_tdd|prach_nr_b4|nr_sa_uplink_timing_test|proc_ra_nr_test|rrc_nr_utils_test'
```

- The RRC tests feed a packed MIB and SIB1, verify the Setup Request and apply encoded reconfigurations.
  The tests also decode the UE capability response, check that RRC waits for the PHY before acknowledging a
  change and verify that a failed change leaves the previous BWP usable.
  A software gNB generates the grants and data. The actual UE slot workers receive the samples and return PUSCH
  samples to the gNB decoder. MAC payloads and the radio endpoints are test doubles.
- The PRACH tests exercise unrestricted FR1 unpaired configurations for 15 and 30 kHz initial access.
  The tested network uses a single transmitted SSB and the first frequency occasion.
- The OpenISAC-Edge gNB at revision `8c4ff962ed` requires equal common and SSB spacing.
  At 30 kHz, every width in the table was tested with OCUDU, Open5GS and userspace tunnel endpoints.
  Each ZeroMQ run established a PDU session and checked a request and reply byte for byte.
  The 15 kHz common and 60 kHz dedicated cases have software channel tests only.
  A USRP link, physical timing margins and sustained throughput still need hardware verification.
