#pragma once

#if CROSSMX_READING_STATS

#include <cstddef>
#include <ctime>

#include "time/TimeState.h"

// The one predicate and formatter behind the status bar clock, the header clock and the Library header date.
// A board without a clock chip shows the time from timeState (raw time()) once a time is known, trusted or
// estimated, and hides it while never synced. A chip board is always shown, read from the chip; with a manual offset
// in effect, the manual time. A chip-board manual record that holds the chip back shows the known time, as above.
// halClock.formatTime() and localTime() stay chip-only; no-chip text never goes through them.
namespace clockDisplay {

// Shown when the board has a chip, or when the time is trusted or estimated.
constexpr bool shouldShow(bool chipAvailable, timeState::State state) {
  return chipAvailable || state != timeState::State::NeverSynced;
}

// shouldShow() for this board right now.
bool shown();

// Local time to display, in the timezone set on the clock. False while hidden.
bool localTime(struct tm& out);

// "08:00" or "8:00 AM" (bufSize >= 6 or 9). False while hidden or when the buffer is too small.
bool formatTime(char* buf, size_t bufSize, bool use12Hour);

}  // namespace clockDisplay

#endif
