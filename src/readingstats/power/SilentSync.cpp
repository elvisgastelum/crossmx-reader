#if CROSSMX_READING_STATS

#include "SilentSync.h"

#include <esp_attr.h>

#include <algorithm>
#include <type_traits>

#include "SleepPolicy.h"
#include "WakeRoute.h"
#include "readingstats/time/ClockPolicy.h"

namespace silentSync {

namespace {
// Change it whenever Record changes: bytes of an older layout then read as no record.
constexpr uint32_t RECORD_MAGIC = 0x31534E53;  // "SNS1"
static_assert(std::is_trivially_copyable_v<Record>, "it lives in raw RTC memory");

// Missing magic word: a power loss or garbage, so no attempt is known.
Record& record() {
  Record& stored = detail::rtc;
  if (stored.magic != RECORD_MAGIC) stored = Record{RECORD_MAGIC, 0, 0, 0, 0};
  return stored;
}
}  // namespace

namespace detail {
RTC_NOINIT_ATTR Record rtc;
}  // namespace detail

bool begin(const bool timerWake, const bool crashRestart) {
  if (!timerWake && detail::rtc.magic != RECORD_MAGIC) return false;
  Record& rec = record();
  const bool silentWakeRan = rec.running != 0;
  // Not set again after a crash, so a second one is an ordinary crash and cannot loop.
  rec.running = timerWake ? 1 : 0;
  if (silentWakeRan && crashRestart) {
    rec.blocked = 1;
  } else if (!timerWake) {
    rec.blocked = 0;
  }
  return wakeRoute::silentStart(timerWake, silentWakeRan, crashRestart);
}

void normalWake() {
  if (detail::rtc.magic != RECORD_MAGIC) return;
  detail::rtc.running = 0;
  detail::rtc.blocked = 0;
}

bool blocked() { return clockPolicy::keepsClock() && record().blocked != 0; }

uint32_t secondsSinceAttempt(const timeSource::Snapshot& clock, const int64_t rawNow) {
  if (!clockPolicy::keepsClock()) return sleepPolicy::NEVER;
  const Record& rec = record();
  uint32_t seconds = sleepPolicy::NEVER;
  const auto consider = [&](const int64_t then) {
    const int64_t age = rawNow - then;
    if (age < 0) return;
    seconds = static_cast<uint32_t>(std::min<int64_t>(seconds, std::min<int64_t>(age, sleepPolicy::NEVER - 1)));
  };
  if (rec.attempted != 0) consider(rec.lastAttempt);
  if (clock.synced) consider(clock.lastSync);
  return seconds;
}

bool due(const uint32_t secondsSinceAttempt) {
  return !blocked() && secondsSinceAttempt >= sleepPolicy::SYNC_INTERVAL_S - DUE_SLACK_S;
}

void started(const int64_t rawNow) {
  if (!clockPolicy::keepsClock()) return;
  Record& rec = record();
  rec.attempted = 1;
  rec.lastAttempt = rawNow;
}

void ended() {
  if (detail::rtc.magic == RECORD_MAGIC) detail::rtc.running = 0;
}

}  // namespace silentSync

#endif
