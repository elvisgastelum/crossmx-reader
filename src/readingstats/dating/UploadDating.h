#pragma once

#if CROSSMX_READING_STATS

#include <cstdint>

#include "Dating.h"

// Dating outside the shared sync process, which gets the time and dates by itself (syncProcess::run). Where network
// time arrives with no upload (a Wi-Fi join from the Wi-Fi screen or a plugin), the main loop dates in the background.
//
// It runs on the main task and touches the SD card, so call it before TLS starts and before the
// framebuffer loan, never inside syncEngine::pull.
namespace dating {

// Asks the main loop to date what is held as soon as this power-on has network time (the Wi-Fi screen
// calls it after a join). It only sets a flag.
void requestBackground();

// Main loop: dates held sessions when a step arrived since the last pass (any connection), or when
// requestBackground() asked and a step exists. At most one attempt per BACKGROUND_RETRY_MS after one that
// did not finish. It does nothing while there is no step. `nowMs` is millis().
constexpr uint32_t BACKGROUND_RETRY_MS = 30000;
// One batch per loop pass: a pass reads the held file, the page sidecar and the session log several times, and the
// loop task serves the screen and the web server. A backlog is worked off over the next loop passes.
constexpr size_t BACKGROUND_PASSES = 1;
// Returns how many plugin events it queued, so the caller can deliver them.
uint16_t pollBackground(uint32_t nowMs);

namespace detail {
void resetBackground();  // exposed so a host test can start from boot
}  // namespace detail

}  // namespace dating

#endif
