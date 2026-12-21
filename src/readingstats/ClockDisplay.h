#pragma once

#if CROSSMX_READING_STATS

#include <cstddef>
#include <ctime>

#include "time/TimeState.h"

// The predicates and formatter behind the status bar clock, the header clock and the header date.
// A board without a clock chip shows the hour only when this power-on was given a time: SNTP, or a manual set
// (both are lost on a power loss). An X4 on battery is powered off in sleep, so after a wake the time is only
// the restored last-known one: the hour hides, while the date shows that estimate. A clock that kept running
// since a sync older than 6 hours (Drifting) keeps its hour shown. Both hide while never synced. The trust
// decision is timeState's; this header only maps its state to what is shown. A chip board is always shown, read
// from the chip; with a manual offset in effect, the manual time.
// A chip-board manual record that holds the chip back shows the known time, as above.
// halClock.formatTime() and localTime() stay chip-only; no-chip text never goes through them.
namespace clockDisplay {

// The hour: shown when the board has a chip, or when the time is trusted, drifting (the clock kept running) or
// manually set this power-on.
constexpr bool shouldShowTime(bool chipAvailable, const timeState::Info& info) {
  return chipAvailable || info.state == timeState::State::Trusted || info.state == timeState::State::Drifting ||
         info.manual;
}

// The date: shown when the board has a chip, or when the time is trusted, drifting or estimated.
constexpr bool shouldShowDate(bool chipAvailable, timeState::State state) {
  return chipAvailable || state != timeState::State::NeverSynced;
}

// shouldShowTime() for this board right now.
bool shown();

// shouldShowDate() for this board right now.
bool dateShown();

// Local time to date by, in the timezone set on the clock: the estimate too. False while the date is hidden.
bool localTime(struct tm& out);

// "08:00" or "8:00 AM" (bufSize >= 6 or 9). False while the hour is hidden or when the buffer is too small.
bool formatTime(char* buf, size_t bufSize, bool use12Hour);

}  // namespace clockDisplay

#endif
