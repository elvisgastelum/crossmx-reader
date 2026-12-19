#if CROSSMX_READING_STATS

#include "TimeState.h"

#include <HalClock.h>
#include <TrustedTime.h>

#include <ctime>

#include "TimeSource.h"

namespace timeState {

namespace {
// A plausible date: from 2025-01-01 UTC to 2100-01-01 UTC, the window lib/TrustedTime accepts.
constexpr int64_t MIN_PLAUSIBLE = 1735689600LL;
constexpr int64_t MAX_PLAUSIBLE = 4102444800LL;

int64_t rawTime() {
#if defined(CROSSMX_HOST_TEST)
  return fake::rawTime;
#else
  return static_cast<int64_t>(time(nullptr));
#endif
}

bool chipPlausible() {
  time_t chip;
  if (!halClock.utcNow(chip)) return false;
  return chip >= MIN_PLAUSIBLE && chip < MAX_PLAUSIBLE;
}
}  // namespace

Info classify(const Inputs& in) {
  if (in.sntpThisPowerOn || in.chipPlausible) return Info{State::Trusted, in.rawNow};
  if (in.floorKnown) return Info{State::Estimated, in.rawNow};
  return Info{State::NeverSynced, 0};
}

Info now() {
  const Inputs in{timeSource::snapshot().trusted, chipPlausible(), trustedtime::trustedNow() != 0, rawTime()};
  return classify(in);
}

}  // namespace timeState

#endif
