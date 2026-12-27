# NR channel emulation on ZeroMQ and UHD

Both `srsue` and `isacue` support [Doppler](#start-with-a-2-hz-oscillation), [AWGN and multipath fading](#noise-and-multipath) on one NR standalone carrier with one antenna. All effects are disabled by default. LTE and NSA keep their existing channel emulator.

**On a USRP, uplink effects change the transmitted waveform.** They apply to the completed IQ samples before timed transmission, including reference signals. In continuous TX mode, uplink noise and delayed paths also affect the zero samples sent between grants. The emulator never starts an extra burst. Downlink effects run after reception and before synchronization and decoding. The examples use ZeroMQ. Over-the-air validation is pending.

## Start with a 2 Hz oscillation

Use these sections in a working UE configuration. If the sections already exist, edit them in place.

```ini
[channel.ul]
enable = true

[channel.ul.hst]
enable = true
model = sinusoidal
period_s = 0.5
displacement_mm = 10
start_on_pdu = true
```

This moves the simulated path by 10 mm on either side of its centre, twice per second. To affect the downlink, use `[channel.dl]` and `[channel.dl.hst]`. Each direction has its own settings and both switches must be on.

For sustained PUSCH observations without an IP traffic source, run [`isacue` with exclusive uplink load](data-sim.md#quick-start). With `srsue`, generate traffic as usual. Doppler applies to scheduled transmissions and does not request grants.

Each enabled direction prints its settings once at startup. For example, the n78 configuration above with DL ARFCN 636666 prints

```text
[INFO] [UE-DOPPLER] UL sinusoidal, fd = 1.48805 Hz, period = 0.5 s, start = first PDU session
```

### Optional downlink shift

Add these sections to the same UE profile to apply a fixed −3.75 Hz shift on receive. The uplink motion keeps its own period and start time. For a downlink-only run, disable `[channel.ul]`.

```ini
[channel.dl]
enable = true

[channel.dl.hst]
enable = true
model = constant
fd_hz = -3.75
start_on_pdu = false
```

This shift starts during cell search. Set `start_on_pdu = true` to leave initial access unaffected. The UE's frequency tracking can correct a constant downlink shift during reception.

## Compare 2 Hz and 5 Hz motion

Follow the [n78 ZeroMQ setup](../README.md#zeromq-on-one-linux-host) through gNB startup. From the repository root, run the following UE command for a 2 Hz recording. Exclusive mode supplies MAC padding and discards ordinary uplink IP traffic.

```sh
sudo ./build/srsue/src/isacue ../O-RAN/configs/ue_n78_zmq.conf \
  --rat.nr.data_sim=100 --rat.nr.data_sim_mode=exclusive \
  --channel.ul.enable=true --channel.ul.hst.enable=true \
  --channel.ul.hst.model=sinusoidal --channel.ul.hst.start_on_pdu=true \
  --channel.ul.hst.displacement_mm=10 --channel.ul.hst.period_s=0.5
```

For a stationary reference, repeat with `displacement_mm=0`. For 5 Hz, keep `displacement_mm=10` and change `period_s` to `0.2`. To try [UHD](../README.md#usrp-b200-and-x310), start with a working USRP link and add the same channel options to the UE command. Keep the radio settings for your hardware.

Record at least four seconds of steady uplink CSI per run. In OpenISAC-CSI, choose **Grid SC**, a **4 s** window, **Remove DC** and the **0.1–6 Hz** view. These measurements used **Fill missing UL** with a 2.5 ms interpolation limit. Pick a subcarrier inside the scheduled allocation. The examples use zero-based grid indices.

| ZeroMQ cell | Grid SC | Peak displacement | Measured bin at 2 Hz | Measured bin at 5 Hz |
| --- | ---: | ---: | ---: | ---: |
| n3, 20 MHz | 36 | 10 mm | 1.9531 Hz | 4.8828 Hz |
| n78, 20 MHz | 300 | 10 mm | 1.9531 Hz | 4.8828 Hz |
| n257, 50 MHz | 186 | 2 mm | 1.9531 Hz | 4.8828 Hz |

The FFT bins in these recordings are 0.24414 Hz apart. On n257, a 10 mm displacement produces a much larger phase swing. Over 0.1–40 Hz, the strongest peaks in those runs were fourth harmonics at 8.0566 Hz and 20.0195 Hz. Use 2 mm on n257 to make the fundamental easier to identify.

## Choose the motion

| `model` | Frequency over time | Settings |
| --- | --- | --- |
| `sinusoidal` | Signed peak Doppler × sin(2πt / period) | Set `period_s` and either `displacement_mm` or `fd_hz`. |
| `constant` | Fixed signed shift | Set `fd_hz`. A positive value rotates IQ counterclockwise. |
| `hst` (default) | Passing train with the [LTE track geometry](../lib/src/phy/channel/hst.c) | Defaults are `period_s = 7.2` and `fd_hz = 750`. |
| `csv` | Piecewise linear frequency trace | Set `csv_file` and omit `fd_hz` and `displacement_mm`. |

**Motion rate and peak Doppler are different quantities.** For a one-way radial displacement amplitude $A$ in metres, period $T$ in seconds and logical carrier $f_c$ in Hz, the peak Doppler is $2\pi A f_c / (299792458\,T)$. The UE uses the configured NR-ARFCN and its paired uplink frequency for FDD. RF tuning overrides leave this calculation unchanged.

| Example | Logical uplink | Motion rate | Peak uplink shift for 10 mm |
| --- | ---: | ---: | ---: |
| n3, 20 MHz, DL ARFCN 368500 | 1747.5 MHz | 2 Hz | 0.7325 Hz |
| n78, 20 MHz, DL ARFCN 636666 | 3549.99 MHz | 2 Hz | 1.4880 Hz |
| n257, 50 MHz, DL ARFCN 2079163 | 27999.84 MHz | 2 Hz | 11.7367 Hz |

## Replay a trace

For `model = csv`, use a path such as `csv_file = motion.csv`. Relative paths start at the process working directory. The UE loads the file once before opening the radio. Use at least two rows with strictly increasing times starting at zero. The header is optional.

```csv
time_s,fd_hz
0,0
0.125,2
0.375,-2
0.5,0
```

The final frequency is held until shutdown. Ending at zero leaves a constant final phase. Use `init_time_s` to offset the profile clock.

By default, both directions measure elapsed radio time from the first received sample, even when a USRP clock starts at a large nonzero timestamp. The wait for the first uplink grant counts towards that time. With `start_on_pdu = true`, each enabled direction starts its Doppler clock on its first block after the first successful PDU session.

## Noise and multipath

Enable the direction and the desired models in the UE profile. The following uplink example combines a fixed noise floor with a static multipath channel. Change `ul` to `dl` for receive-side emulation. Set the direction switch only once if combining models.

```ini
[channel.ul]
enable = true

[channel.ul.awgn]
enable = true
signal_power = -12
snr = 35

[channel.ul.fading]
enable = true
model = epa0
```

The [NR channel](src/phy/nr/channel.cc) applies Doppler rotation, adds complex white Gaussian noise, then filters the result through the multipath channel. Each stage is optional. Noise and fading start during initial access, even with `hst.start_on_pdu = true`. UL and DL use independent, repeatable random streams.

**AWGN** uses a fixed reference. The total complex noise power before fading is `signal_power - snr` in dBFS, or −47 dBFS here. Set `signal_power` to the mean active IQ power at the emulator input for the intended SNR. The UE does not rescale the noise for each grant. The inherited defaults are 30 dBFS on UL, 0 dBFS on DL and 30 dB SNR in both directions. Set both values explicitly when switching radio backends.

**Fading** uses the [EPA, EVA and ETU delay and power tables](../lib/src/phy/channel/fading.c) from TS 36.104. The mean path powers sum to one. The number after the profile name sets the maximum scatterer Doppler in Hz.

| Model | Paths | Maximum excess delay | Maximum Doppler |
| --- | ---: | ---: | ---: |
| `epa0` | 7 | 410 ns | 0 Hz (static) |
| `epa5` | 7 | 410 ns | 5 Hz |
| `eva70` | 9 | 2.51 µs | 70 Hz |
| `etu300` | 9 | 5 µs | 300 Hz |

Each tap sums 16 scattered waves. The fractional-delay filter adds a common 16-sample delay per enabled direction. Fading advances through TDD gaps on the radio clock. Use `none` to bypass it. To isolate 2 Hz or 5 Hz motion in CSI, use sinusoidal motion alone.

Only active **downlink fading** enables two additional receiver checks. After a failed wideband [PBCH](../lib/src/phy/sync/ssb.c) check, the UE can retry using per-tone pilot estimates. For a weak [PDCCH](../lib/src/phy/ch_estimation/dmrs_pdcch.c) candidate, it also checks pilot coherence within each resource element group. Both checks use received DM-RS and work the same way on ZeroMQ and UHD.

Long delay spreads can exceed the cyclic prefix, especially at 120 kHz SCS. Deep fades can cause retransmissions or prevent access. For a conservative ZeroMQ baseline with `epa0` and the noise settings above, the n3, n78 and n257 session tests capped both `cell_cfg.pdsch.max_ue_mcs` and `cell_cfg.pusch.max_ue_mcs` at 9 on the gNB.

## Check the result

The [UE Doppler implementation](src/phy/nr/doppler.cc) integrates instantaneous frequency into phase. Elapsed radio time includes gaps in TDD transmission. A ZeroMQ simulation may run slower than wall time.

For uplink validation, compare CSI on the same subcarriers, allocation and DMRS symbol. Unwrap the slot counter across the 10.24 s frame-number rollover, then unwrap phase and use the actual elapsed slot times. For sinusoidal motion, fit a sinusoid to phase. Its amplitude in radians divided by `period_s` gives peak Doppler in Hz. An FFT of the complex CSI can also show harmonics.

**Check timing advance before interpreting a phase step as motion.** A change of $d$ samples in arrival time adds a phase slope of $-2\pi d/N_{\rm FFT}$ radians per subcarrier. The Doppler emulator rotates all subcarriers together. Check the UE MAC log for `DL TA:` commands and compare several subcarriers around each step. For a quick measurement, use a section with stable timing advance. To keep the whole capture, compensate the measured delay changes before fitting the phase.

The Doppler rotation applies one common phase to the waveform. The receiver's normal frequency tracking remains active.
