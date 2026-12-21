#pragma once

#if CROSSMX_READING_STATS

#include <cstddef>
#include <cstdint>

#include "ClockSyncRun.h"
#include "network/WifiJoin.h"

// The work behind the "Syncing device" page at a power-button wake: whether it runs (SplashRule.h), the marker file
// that shows a crash in it, and the clock sync with its time limit. It draws nothing; the caller owns the page.
// The attempt record lives in RTC memory, so it survives deep sleep and a restart, not a power loss.
namespace splashRun {

// From the start of the page, the join included.
constexpr uint32_t LIMIT_MS = 20000;
constexpr uint32_t TIME_WAIT_MS = 5000;
// The background pass of the main loop dates the rest after the restart.
constexpr size_t DATING_PASSES = 4;
constexpr char MARKER_PATH[] = "/.crosspoint/sync_splash.run";

// Plain: RTC memory is not constructed.
struct Record {
  uint32_t magic;
  uint32_t span;        // the power-on span of the attempt
  int64_t lastAttempt;  // raw clock, successful or not
};

namespace detail {
extern Record rtc;  // exposed so a host test can clear it like a power loss
}  // namespace detail

// True when the last splash ended in a crash, a reset or a power loss. Removes the marker file. With the clock
// policy off it returns false and does not touch the SD card.
bool takeMarker();

// Should the splash run? If so, writes the marker file and notes the attempt. A marker that cannot be written means
// no splash: a crash in it would not be seen.
bool start(bool userWake);

// `startedAt` is millis() at the start of the page. Dates held sessions after a sync. Returns with the radio off,
// except after SYNCED with keepRadio: then it is still on and the caller ends it with clockSyncRun::radioOff().
clockSyncRun::Result sync(uint32_t startedAt, wifiJoin::StopFn stop, void* stopContext, bool keepRadio = false);

// Removes the marker. Last call, before the restart or the sleep.
void ended();

}  // namespace splashRun

#endif
