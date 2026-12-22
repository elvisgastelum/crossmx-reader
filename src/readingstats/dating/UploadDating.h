#pragma once

#if CROSSMX_READING_STATS

#include <cstdint>

#include "Dating.h"
#include "readingstats/time/NetworkTime.h"

// What every upload path does before it uploads: get network time when held sessions need it, date
// them, append them (dating::dateAndPublish), and only then let the caller upload. The upload paths are
// the All Devices Sync button and the manual book sync; the sync at sleep dates in syncProcess::run(). Where
// network time arrives with no upload (a Wi-Fi join from the Wi-Fi screen or a plugin), the main loop dates in the
// background.
//
// Both entries run on the main task and touch the SD card, so call them before TLS starts and before the
// framebuffer loan, never inside syncEngine::pull.
namespace dating {

// Text the foreground paths show while they wait. The caller maps each value to its string
// (STR_RS_CLOCK_GETTING_TIME, STR_RS_CLOCK_TIME_TIMEOUT) and draws it; READY has none, it asks the
// caller to draw the line it showed before the wait, since the screen stays frozen during the upload.
enum class Notice : uint8_t {
  GETTING_TIME,  // before the wait starts
  TIMED_OUT,     // the wait ended with no network time
  READY,         // the wait ended with network time: put the caller's own status line back
};
using NoticeFn = void (*)(void* context, Notice notice);

enum class Prepared : uint8_t {
  NOTHING_HELD,  // no held session: no wait, no dating, the upload goes on
  DATED,         // dating ran (see Upload::result for what it published)
  TIMED_OUT,     // no network time in networkTime::WAIT_MS: the sessions stay held for a later sync
};

struct Upload {
  Prepared prepared = Prepared::NOTHING_HELD;
  Result result;
  bool waited = false;  // the wait ran, so the caller may have to redraw its own status line
};

// Waits for network time only when held sessions exist and the clock is not trusted network time (networkTime::needed),
// shows the notices through `notice` (null for none), then dates and publishes. A held session is
// never in the session log, so on TIMED_OUT the upload that follows sends none of them.
Upload dateBeforeUpload(NoticeFn notice = nullptr, void* context = nullptr);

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
