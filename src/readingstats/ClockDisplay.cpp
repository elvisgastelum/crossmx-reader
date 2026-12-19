#if CROSSMX_READING_STATS

#include "ClockDisplay.h"

#include <HalClock.h>

#include <cstdio>

namespace clockDisplay {

bool shown() {
  // A chip board never needs the time state: no extra chip read on every status bar draw.
  if (halClock.isAvailable()) return true;
  return shouldShow(false, timeState::now().state);
}

bool localTime(struct tm& out) {
  if (halClock.isAvailable()) return halClock.localTime(out);
  const timeState::Info info = timeState::now();
  if (!shouldShow(false, info.state)) return false;
  const time_t known = static_cast<time_t>(info.knownNow);
  return localtime_r(&known, &out) != nullptr;
}

bool formatTime(char* buf, size_t bufSize, bool use12Hour) {
  if (halClock.isAvailable()) return halClock.formatTime(buf, bufSize, use12Hour);
  if (bufSize < (use12Hour ? 9u : 6u)) return false;
  struct tm local;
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
