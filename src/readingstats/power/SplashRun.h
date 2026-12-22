#pragma once

#if CROSSMX_READING_STATS

#include <cstddef>
#include <cstdint>

#include "ClockSyncRun.h"
#include "network/WifiJoin.h"

// The work behind the "Syncing device" page at a power-button wake: whether it runs (SplashRule.h), the marker file
// that shows a crash in it, and the clock sync with its time limit. It draws nothing; the caller owns the page.
namespace splashRun {

// From the start of the page, the join included.
constexpr uint32_t LIMIT_MS = 20000;
constexpr uint32_t TIME_WAIT_MS = 5000;
// The background pass of the main loop dates the rest after the restart.
constexpr size_t DATING_PASSES = 4;
constexpr char MARKER_PATH[] = "/.crosspoint/sync_splash.run";

// True when the last splash ended in a crash, a reset or a power loss. Removes the marker file.
bool takeMarker();

// Should the splash run? If so, writes the marker file and restarts syncAge. A marker that cannot be written means
// no splash: a crash in it would not be seen. Loads KOREADER_STORE after a user wake.
bool start(bool userWake);

// `startedAt` is millis() at the start of the page. Dates held sessions after a sync. Returns with the radio off,
// except after SYNCED with keepRadio: then it is still on and the caller ends it with clockSyncRun::radioOff().
clockSyncRun::Result sync(uint32_t startedAt, wifiJoin::StopFn stop, void* stopContext, bool keepRadio = false);

// Removes the marker. Last call, before the restart or the sleep.
void ended();

}  // namespace splashRun

#endif
