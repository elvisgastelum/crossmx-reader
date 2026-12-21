#pragma once

#if CROSSMX_READING_STATS

#include <cstddef>
#include <cstdint>
#include <ctime>

#include "time/TimeState.h"

// The predicates and formatter behind the status bar clock, the header clock and the header date.
// A board without a clock chip shows the hour only when this power-on was given a time: SNTP, or a manual set
// (both are lost on a power loss). An X4 on battery is powered off in sleep, so after a wake the time is only
// the restored last-known one: the hour hides, while the date shows that estimate. A clock that kept running
// since a sync older than 6 hours (Drifting) keeps its hour shown. Both hide while never synced. The trust
// decision is timeState's; this header only maps its state to what is shown. A chip board is always shown, read
// from the chip; with a manual offset in effect, the manual time.
// With the clock policy on (clockPolicy::keepsClock()) the texts say how far to believe them: "~13:00" while
// drifting or set by hand, "--:--" after a battery cut (the date then reads "~December 20, 2026"), plain while
// trusted. A chip's own time is never marked.
// A chip-board manual record that holds the chip back shows the known time, as above.
// halClock.formatTime() and localTime() stay chip-only; no-chip text never goes through them.
namespace clockDisplay {

// How the hour is marked: "13:00", "~13:00" or "--:--".
enum class HourMark : uint8_t { None, About, Unknown };

// The longest hour text, "~12:00 PM", with its NUL.
constexpr size_t TEXT_SIZE = sizeof("~12:00 PM");

// An estimate nobody set by hand: the battery was cut and the clock runs from the saved time. Policy on only.
constexpr bool afterCut(bool keepsClock, const timeState::Info& info) {
  return keepsClock && info.state == timeState::State::Estimated && !info.manual;
}

constexpr HourMark hourMark(bool keepsClock, const timeState::Info& info) {
  if (!keepsClock) return HourMark::None;
  if (afterCut(keepsClock, info)) return HourMark::Unknown;
  if (info.state == timeState::State::Drifting || info.manual) return HourMark::About;
  return HourMark::None;
}

// The hour: shown when the board has a chip, or when the time is trusted, drifting (the clock kept running) or
// manually set this power-on. With the clock policy on it also shows after a battery cut, as "--:--".
constexpr bool shouldShowTime(bool chipAvailable, const timeState::Info& info, bool keepsClock = false) {
  return chipAvailable || info.state == timeState::State::Trusted || info.state == timeState::State::Drifting ||
         info.manual || afterCut(keepsClock, info);
}

// The date: shown when the board has a chip, or when the time is trusted, drifting or estimated.
constexpr bool shouldShowDate(bool chipAvailable, timeState::State state) {
  return chipAvailable || state != timeState::State::NeverSynced;
}

// shouldShowTime() for this board right now.
bool shown();

// shouldShowDate() for this board right now.
bool dateShown();

// Is the shown date the estimate after a battery cut, so it gets a "~"? False with the policy off or when the
// date is read from the chip.
bool dateAfterCut();

// Local time to date by, in the timezone set on the clock: the estimate too. False while the date is hidden.
bool localTime(struct tm& out);

// "08:00" or "8:00 AM", with a "~" in front or "--:--" instead, as above (bufSize >= 6 or 9, one more for "~";
// "--:--" needs 6). False while the hour is hidden or when the buffer is too small.
bool formatTime(char* buf, size_t bufSize, bool use12Hour);

}  // namespace clockDisplay

#endif
