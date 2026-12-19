#if CROSSMX_READING_STATS

#include "TimeState.h"

#include <HalClock.h>
#include <TrustedTime.h>

#include <ctime>

#include "ManualClock.h"
#include "TimeSource.h"

namespace timeState {

namespace {
// A plausible date: from 2025-01-01 UTC to 2100-01-01 UTC, the window lib/TrustedTime accepts.
constexpr int64_t MIN_PLAUSIBLE = 1735689600LL;
constexpr int64_t MAX_PLAUSIBLE = 4102444800LL;

bool chipPlausible() {
  int64_t chip;
  return chipEpoch(chip);
}
}  // namespace

int64_t rawTime() {
#if defined(CROSSMX_HOST_TEST)
  return fake::rawTime;
#else
  return static_cast<int64_t>(time(nullptr));
#endif
}

bool chipEpoch(int64_t& out) {
  time_t chip;
  if (!halClock.utcNow(chip) || chip < MIN_PLAUSIBLE || chip >= MAX_PLAUSIBLE) return false;
  out = static_cast<int64_t>(chip);
  return true;
}

Info classify(const Inputs& in) {
  if (in.sntpThisPowerOn) return Info{State::Trusted, in.rawNow};
  if (in.manualActive) return Info{in.chipPlausible ? State::Trusted : State::Estimated, in.manualNow, true};
  if (in.chipPlausible) return Info{State::Trusted, in.rawNow};
  if (in.floorKnown) return Info{State::Estimated, in.rawNow};
  return Info{State::NeverSynced, 0};
}

Info now() {
  int64_t manualNow = 0;
  const bool manualActive = manualClock::now(manualNow);
  // A checked manual setting whose chip write is still due: the chip is known wrong.
  const Inputs in{timeSource::snapshot().trusted,
                  chipPlausible() && !manualClock::chipWriteDue(),
                  trustedtime::trustedNow() != 0,
                  rawTime(),
                  manualActive,
                  manualNow};
  return classify(in);
}

}  // namespace timeState

#endif
