# Doppler emulation for NR SA over ZeroMQ

Both `srsue` and `isacue` can rotate the complex samples on a single NR standalone carrier with one antenna. Set `device_name = zmq` under `[rf]`. No gNB changes are needed. The effect is disabled by default. LTE and NSA keep their existing channel emulator.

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

This moves the simulated path by 10 mm on either side of its centre, twice per second. The UE rotates the completed uplink waveform before the timed transmit call, including reference signals. To affect the downlink, use `[channel.dl]` and `[channel.dl.hst]`. Rotation then runs immediately after each receive call, before synchronization and decoding. Each direction has its own settings and both switches must be on.

For sustained PUSCH observations without an IP traffic source, run [`isacue` with exclusive uplink load](data-sim.md#quick-start). With `srsue`, generate traffic as usual. Doppler applies to scheduled transmissions and does not request grants.

Each enabled direction prints its settings once at startup. For example, the n78 configuration above with DL ARFCN 636666 prints

```text
[INFO] [UE-DOPPLER] UL sinusoidal, fd = 1.48805 Hz, period = 0.5 s, start = first PDU session
```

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

The final frequency is held until shutdown. Ending at zero leaves a constant final phase. Use `init_time_s` to offset the profile clock. By default, time follows the ZeroMQ sample timestamps from startup. With `start_on_pdu = true`, each direction sets its origin on its first block after the first successful PDU session. Earlier samples pass through unchanged.

## Check the result

The [UE Doppler implementation](src/phy/nr/doppler.cc) integrates instantaneous frequency into phase. Elapsed radio time includes gaps in TDD transmission. A ZeroMQ simulation may run slower than wall time.

For uplink validation, compare CSI on the same subcarriers, allocation and DMRS symbol. Unwrap the slot counter across the 10.24 s frame-number rollover, then unwrap phase and use the actual elapsed slot times. For sinusoidal motion, fit a sinusoid to phase. Its amplitude in radians divided by `period_s` gives peak Doppler in Hz. An FFT of the complex CSI can also show harmonics.

**Check timing advance before interpreting a phase step as motion.** A change of $d$ samples in arrival time adds a phase slope of $-2\pi d/N_{\rm FFT}$ radians per subcarrier. The Doppler emulator rotates all subcarriers together. Check the UE MAC log for `DL TA:` commands and compare several subcarriers around each step. For a quick measurement, use a section with stable timing advance. To keep the whole capture, compensate the measured delay changes before fitting the phase.

The model applies one common phase to the entire waveform. Separate reflected paths, propagation delay, fading and AWGN are outside this NR mode. The receiver's normal frequency tracking remains active.
