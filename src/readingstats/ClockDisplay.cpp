#if CROSSMX_READING_STATS

#include "ClockDisplay.h"

#include <HalClock.h>

#include <cstdio>

#include "time/ManualClock.h"

namespace clockDisplay {

bool shown() {
  // A chip board never needs the time state: no extra chip read on every status bar draw.
  if (halClock.isAvailable()) return true;
  return shouldShowTime(false, timeState::now());
}

bool dateShown() {
  if (halClock.isAvailable()) return true;
  return shouldShowDate(false, timeState::now().state);
}

namespace {
// The manual time as local time, on a chip board with an offset in effect.
bool manualLocalTime(struct tm& out) {
  int64_t manual = 0;
  if (!manualClock::now(manual)) return false;
  const time_t known = static_cast<time_t>(manual);
  return localtime_r(&known, &out) != nullptr;
}
}  // namespace

bool localTime(struct tm& out) {
  if (halClock.isAvailable()) {
    if (manualLocalTime(out)) return true;
    // A chip a manual record marks wrong is not shown: fall through to the time state.
    if (!manualClock::chipOverridden()) return halClock.localTime(out);
  }
  const timeState::Info info = timeState::now();
  if (!shouldShowDate(false, info.state)) return false;
  const time_t known = static_cast<time_t>(info.knownNow);
  return localtime_r(&known, &out) != nullptr;
}

bool formatTime(char* buf, size_t bufSize, bool use12Hour) {
  struct tm local;
  const bool chip = halClock.isAvailable();
  if (chip && !manualClock::chipOverridden() && !manualLocalTime(local)) {
    return halClock.formatTime(buf, bufSize, use12Hour);
  }
  if (bufSize < (use12Hour ? 9u : 6u)) return false;
  if (!chip && !shouldShowTime(false, timeState::now())) return false;
  if (!localTime(local)) return false;
  if (use12Hour) {
    int hour12 = local.tm_hour % 12;
    if (hour12 == 0) hour12 = 12;
    snprintf(buf, bufSize, "%d:%02d %s", hour12, local.tm_min, local.tm_hour >= 12 ? "PM" : "AM");
  } else {
    snprintf(buf, bufSize, "%02d:%02d", local.tm_hour, local.tm_min);
  }
  return true;
}

}  // namespace clockDisplay

#endif
