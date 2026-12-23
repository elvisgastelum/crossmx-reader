#pragma once

#if CROSSMX_READING_STATS

#include <cstddef>
#include <cstdint>

// The start and the end of the "Syncing device" page at a power-button wake: whether it runs (SplashRule.h), the marker
// file that shows a crash in it, and its limits. The sync itself is sync/SplashSync.h. The caller owns the page.
namespace splashRun {

// From the start of the page, the join included.
constexpr uint32_t LIMIT_MS = 20000;
constexpr uint32_t TIME_WAIT_MS = 5000;  // for the network time, once joined
// The background pass of the main loop dates the rest after the page.
constexpr size_t DATING_PASSES = 4;
constexpr char MARKER_PATH[] = "/.crosspoint/sync_splash.run";

// True when the last splash ended in a crash, a reset or a power loss. Removes the marker file.
bool takeMarker();

// Should the splash run? If so, writes the marker file and restarts syncAge. A marker that cannot be written means
// no splash: a crash in it would not be seen. Loads KOREADER_STORE after a user wake.
//
// The attempt counts, not its success: a splash that failed or was skipped with the power button waits 3 hours too, or
// a reader away from its network would wait at every wake. The sync at sleep does not wait. A board that cannot measure
// the 3 hours tries at every user wake: an X4 that does not keep its clock, and a clock chip without a plausible time,
// until network time has set it.
bool start(bool userWake);

// Removes the marker. Last call, before the wake target opens or the device sleeps.
void ended();

}  // namespace splashRun

#endif
