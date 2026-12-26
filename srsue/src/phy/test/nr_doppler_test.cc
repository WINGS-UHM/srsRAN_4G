// SPDX-License-Identifier: AGPL-3.0-or-later

#include "srsran/common/test_common.h"
#include "srsue/hdr/phy/nr/doppler.h"
#include <array>
#include <cmath>
#include <cstdlib>
#include <unistd.h>

using namespace srsue::nr;

int main()
{
  doppler         channel;
  doppler::args_t args;
  std::string     error;

  // The first block after access sets the origin. A gap in TDD must advance the oscillator
  // even when no samples are sent, including across a system frame number rollover.
  auto ready         = std::make_shared<std::atomic<bool> >(false);
  args.session_ready = ready;
  args.model         = "sinusoidal";
  args.fd_hz         = 3.5;
  args.period_s      = 0.5;
  for (double rate : {23.04e6, 61.44e6, 491.52e6}) {
    ready->store(false);
    TESTASSERT(channel.init(args, rate, error));
    std::array<cf_t, 2049> samples;
    samples.fill(1.0f);
    channel.apply(samples.data(), samples.size(), {9, 0.0});
    for (cf_t sample : samples) {
      TESTASSERT(sample == 1.0f);
    }
    ready->store(true);
    channel.apply(samples.data(), 1, {10, 0.125});
    TESTASSERT(samples[0] == 1.0f);

    // Split the block at an arbitrary sample. Both parts should match the integrated frequency.
    constexpr unsigned split = 733;
    channel.apply(samples.data(), split, {10, 0.25});
    channel.apply(samples.data() + split, samples.size() - split, {10, 0.25 + split / rate});
    for (unsigned i = 0; i != samples.size(); ++i) {
      double t     = 0.125 + i / rate;
      double phase = args.fd_hz * args.period_s * (1 - std::cos(2 * M_PI * t / args.period_s));
      TESTASSERT(std::abs(__real__ samples[i] - std::cos(phase)) < 2e-5);
      TESTASSERT(std::abs(__imag__ samples[i] - std::sin(phase)) < 2e-5);
    }
  }

  args.session_ready.reset();
  args.model       = "constant";
  args.fd_hz       = -2.0;
  args.init_time_s = 0.125;
  TESTASSERT(channel.init(args, 23.04e6, error));
  cf_t sample = 1.0f;
  channel.apply(&sample, 1, {0, 0.0});
  TESTASSERT(std::abs(__real__ sample) < 1e-6 && std::abs(__imag__ sample + 1) < 1e-6);

  // A GPS time origin must preserve a one-sample offset across the whole-second boundary.
  constexpr time_t epoch = 1700000000;
  args.fd_hz             = 40000;
  args.init_time_s       = 0;
  TESTASSERT(channel.init(args, 491.52e6, error));
  channel.set_time_origin({epoch, 0.875});
  sample = 1.0f;
  channel.apply(&sample, 1, {epoch + 1, 0.125 + 1.0 / 491.52e6});
  TESTASSERT(std::abs(__imag__ sample - std::sin(2 * M_PI * args.fd_hz / 491.52e6)) < 1e-6);

  // Opposite train passes have conjugate phases and the full trip has zero net shift.
  args.model       = "hst";
  args.init_time_s = 0;
  args.fd_hz       = 1;
  args.period_s    = 1;
  TESTASSERT(channel.init(args, 23.04e6, error));
  cf_t outbound = 1.0f;
  cf_t inbound  = 1.0f;
  channel.apply(&outbound, 1, {0, 0.25});
  channel.apply(&inbound, 1, {0, 0.75});
  TESTASSERT(__imag__ outbound < -0.99f && __imag__ inbound > 0.99f);
  TESTASSERT(std::abs(__real__ outbound - __real__ inbound) < 1e-6);
  sample = 1.0f;
  channel.apply(&sample, 1, {1, 0.0});
  TESTASSERT(sample == 1.0f);
  args.period_s = 0;
  TESTASSERT(!channel.init(args, 23.04e6, error));

  // A 0 to 2 Hz ramp over one second accumulates a quarter cycle in the first half second.
  args.model    = "csv";
  args.period_s = 1;
  TESTASSERT(!channel.init(args, 23.04e6, error));
  char           path[]  = "nr_doppler_XXXXXX";
  constexpr char trace[] = "time_s,fd_hz\n0,0\n1,2\n";
  int            fd      = mkstemp(path);
  TESTASSERT(fd >= 0);
  ssize_t written = write(fd, trace, sizeof(trace) - 1);
  close(fd);
  args.csv_file = path;
  bool loaded   = written == static_cast<ssize_t>(sizeof(trace) - 1) && channel.init(args, 23.04e6, error);
  unlink(path);
  TESTASSERT(loaded);
  // The radio clock may be well beyond the last CSV knot when the receiver starts.
  channel.set_time_origin({epoch, 0.75});
  for (srsran_timestamp_t t : {srsran_timestamp_t{epoch + 1, 0.25}, srsran_timestamp_t{epoch + 1, 0.875}}) {
    sample = 1.0f;
    channel.apply(&sample, 1, t);
    TESTASSERT(std::abs(__real__ sample) < 1e-6 && std::abs(__imag__ sample - 1) < 1e-6);
  }
  return SRSRAN_SUCCESS;
}
