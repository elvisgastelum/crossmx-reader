#if CROSSMX_READING_STATS

#include "TimeState.h"

#include <HalClock.h>
#include <TrustedTime.h>

#include <ctime>

#include "ClockPolicy.h"
#include "ManualClock.h"
#include "TimeSource.h"

namespace timeState {

namespace {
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

bool plausible(const int64_t epoch) { return epoch >= MIN_PLAUSIBLE && epoch < MAX_PLAUSIBLE; }

bool chipEpoch(int64_t& out) {
  time_t chip;
  if (!halClock.utcNow(chip) || !plausible(static_cast<int64_t>(chip))) return false;
  out = static_cast<int64_t>(chip);
  return true;
}

bool chipDate(int64_t& out) { return !manualClock::chipOverridden() && chipEpoch(out); }

bool dateEpoch(int64_t& out) {
  if (manualClock::now(out) || chipDate(out)) return true;
  const Info info = now();
  if (info.state == State::NeverSynced) return false;
  out = info.knownNow;
  return true;
}

Info classify(const Inputs& in) {
  if (in.sntpThisPowerOn && clockPolicy::syncTrusted(in.keepsClock, in.lastSync, in.rawNow)) {
    return Info{State::Trusted, in.rawNow};
  }
  if (in.manualActive) {
    return Info{in.chipPlausible && !in.keepsClock ? State::Trusted : State::Estimated, in.manualNow, true};
  }
  if (in.chipPlausible) return Info{State::Trusted, in.rawNow};
  if (in.sntpThisPowerOn) return Info{State::Drifting, in.rawNow};
  if (in.floorKnown) return Info{State::Estimated, in.rawNow};
  return Info{State::NeverSynced, 0};
}

Info now() {
  int64_t manualNow = 0;
  const bool manualActive = manualClock::now(manualNow);
  // An active manual time runs over the chip, so with the policy off a readable chip keeps it trusted. Otherwise the
  // chip counts only as dateEpoch() reads it (chipDate): a manual record holds back a chip it knows is wrong.
  int64_t chip = 0;
  const timeSource::Snapshot snapshot = timeSource::snapshot();
  const Inputs in{snapshot.synced,
                  manualActive ? chipPlausible() : chipDate(chip),
                  trustedtime::trustedNow() != 0,
                  rawTime(),
                  manualActive,
                  manualNow,
                  snapshot.lastSync,
                  clockPolicy::keepsClock()};
  return classify(in);
}

}  // namespace timeState

#endif
