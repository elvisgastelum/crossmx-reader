#pragma once

#if CROSSMX_READING_STATS

#include <cstddef>
#include <cstdint>

#include "SessionLogReader.h"

// Every number the reading-stats screens and the stats upload show, from one pass
// over the session log. Pure: no file, clock or heap access. The caller reads the
// log with SessionLogReader, looks up page counts in PageSidecar, and passes the
// board's clock state in.
//
// Days are local calendar days counted from 2000-01-01 (day 0). A session belongs
// to the day and hour of its start in its own logged UTC offset; a session that
// crosses midnight is not split.
namespace StatsMath {

constexpr int32_t NO_DAY = -1;
// 2100-01-01 UTC. Later starts are treated as undated, so day numbers stay small.
constexpr int64_t MAX_DATED_START = 4102444800;
// Whole-book progress is stored in basis points: 0..PROGRESS_FULL_BP.
constexpr uint16_t PROGRESS_FULL_BP = 10000;
constexpr uint16_t FINISHED_BP = 9800;
constexpr size_t RECENT_DAYS = 7;
constexpr size_t CALENDAR_WEEKS = 12;
constexpr size_t CALENDAR_DAYS = CALENDAR_WEEKS * 7;
// Reading-history bitmap of the stats upload (crosspoint-sync docs/API.md,
// PUT /api/v1/stats/global): bit N is day anchor_day - N, LSB first in each byte.
constexpr size_t HISTORY_DAYS = 730;
constexpr size_t HISTORY_BYTES = 92;
constexpr size_t HISTORY_B64_SIZE = 125;  // 124 base64 characters and a NUL
// Distinct books whose finish is remembered, so a reread does not count again.
constexpr size_t MAX_FINISHED_BOOKS = 256;

// The finished rule: progress reached 98%, or the server says so. serverFinished: the server sent a
// finished_at (its own 98% rule, a manual status or a device's finish date).
constexpr bool isFinished(const uint16_t progressBp, const bool serverFinished = false) {
  return serverFinished || progressBp >= FINISHED_BP;
}
// Whether a logged session finishes its book. It may start past 98%: short sessions are not logged, so
// the one that crossed 98% can be missing. A session that starts at the very end only reopens the book.
constexpr bool sessionFinishes(const uint16_t fromBp, const uint16_t toBp) {
  return fromBp < PROGRESS_FULL_BP && isFinished(toBp);
}

// Array order of the upload's tod field: [morning, afternoon, evening, night].
enum TimeOfDay : uint8_t { MORNING, AFTERNOON, EVENING, NIGHT, TIME_OF_DAY_COUNT };

// Local day of a Unix time. NO_DAY before 2000-01-01 UTC (no clock was set),
// from MAX_DATED_START on (a corrupt log line), or when the local date falls
// before 2000-01-01.
int32_t localDay(int64_t unixSeconds, int16_t utcOffsetMinutes);
// Local hour 0..23. Only meaningful when localDay() is not NO_DAY.
uint8_t localHour(int64_t unixSeconds, int16_t utcOffsetMinutes);
// Offset of local time from UTC at a Unix time, in minutes, clamped to
// -720..840: the rule the session log uses for each line's tz field.
int16_t utcOffsetMinutesAt(int64_t unixSeconds);
// Today as a local day, dated like the session log dates sessions.
// hasClockChip: halClock.isAvailable(). nowUnixSeconds: readingSessionLog::clockNow().
// NO_DAY without a clock chip or while the clock reads no date.
int32_t today(bool hasClockChip, int64_t nowUnixSeconds);
// Today from a known time, on any board: NO_DAY when knownNow is 0 (never synced, see
// timeState::now) or reads no date. localStats::today() feeds it from the time state.
int32_t today(int64_t knownNow);
// Night 0-6, morning 6-12, afternoon 12-18, evening 18-24.
TimeOfDay timeOfDay(uint8_t hour);
// 0 = Monday .. 6 = Sunday. Day 0 (2000-01-01) was a Saturday.
uint8_t weekday(int32_t day);
// Standard base64 with padding. out needs 4 * ceil(size / 3) + 1 bytes; returns
// false (and writes an empty string when outSize > 0) when it is too small.
bool encodeBase64(const uint8_t* data, size_t size, char* out, size_t outSize);

// Figures every board shows. Undated sessions count here too.
struct Totals {
  uint32_t sessions = 0;
  uint64_t seconds = 0;
  uint32_t avgSessionSeconds = 0;  // seconds / sessions, rounded down
  uint32_t longestSessionSeconds = 0;
  uint32_t booksFinished = 0;
  uint32_t pages = 0;                 // forward pages of sessions with a sidecar record
  uint32_t pagesPerMinuteTenths = 0;  // pages / minutes of those sessions, times 10
  uint32_t undatedSessions = 0;       // started before 2000-01-01 or from MAX_DATED_START on
  uint32_t readingDays = 0;           // distinct days with a dated session
  int32_t firstDay = NO_DAY;          // oldest dated session ("Reading since")
};

// Local day figures. Only boards with a clock chip show them.
struct ScreenDays {
  uint32_t todaySeconds = 0;
  uint32_t lastDaysSeconds[RECENT_DAYS] = {};  // index 0 = 6 days ago, 6 = today
  uint32_t sevenDayAvgSeconds = 0;             // sum of lastDaysSeconds / 7
  uint32_t thisWeekSeconds = 0;                // Monday through today
  uint32_t currentStreak = 0;                  // run ending today, or yesterday while today is unread
  uint32_t longestStreak = 0;
  uint32_t tod[TIME_OF_DAY_COUNT] = {};  // seconds, Reading Rhythm
  uint32_t dow[7] = {};                  // seconds, Monday first
  // Last 12 weeks calendar, Monday-first weeks ending with this week: index 0 is
  // Monday 11 weeks ago, index 83 this week's Sunday. Days after today are 0.
  uint8_t calendar[CALENDAR_DAYS] = {};
};

// Global snapshot of the stats upload (PUT /api/v1/stats/global). Built on every
// board: buckets take every session dated 2000-01-01 or later.
struct Snapshot {
  uint32_t sessions = 0;
  uint64_t seconds = 0;
  uint32_t pages = 0;
  uint32_t completed = 0;
  uint32_t tod[TIME_OF_DAY_COUNT] = {};
  uint32_t dow[7] = {};
  int32_t anchorDay = NO_DAY;  // NO_DAY: no clock and no dated session
  uint32_t streak = 0;         // all-time longest streak
  uint8_t history[HISTORY_BYTES] = {};
  char historyB64[HISTORY_B64_SIZE] = {};
};

// About 4.3 KB, mostly the finished-book keys: allocate it once per rebuild,
// not on a task stack.
class Accumulator {
 public:
  // hasClockChip: halClock.isAvailable(). today: localDay() of the current time
  // with the current UTC offset, NO_DAY while the clock reads before 2000. Pass
  // only NO_DAY or a localDay() result.
  Accumulator(bool hasClockChip, int32_t today);

  // Adds one session in log order. Dates need not rise inside the history window: a held session
  // is logged late, and streaks and reading days come from the ring. pagesKnown is false when PageSidecar has no
  // record for it. Returns true when this session finished its book: the first
  // session of that doc that sessionFinishes() accepts.
  bool add(const SessionLogReader::Session& session, bool pagesKnown, uint16_t forwardPages);

  Totals totals() const;
  // False, leaving out untouched, without a clock chip or while today is NO_DAY.
  bool screenDays(ScreenDays& out) const;
  void snapshot(Snapshot& out) const;
  // The finished list is full: a later reread of a book not in it counts again.
  bool finishedListFull() const { return finishedCount_ >= MAX_FINISHED_BOOKS; }

 private:
  bool markFinished(const char* doc);
  void setHistoryDay(int32_t day);
  bool historyBit(int32_t day) const;
  int32_t anchorDay() const;
  uint32_t longestHistoryRun() const;

  bool hasClockChip_;
  int32_t today_;
  Totals totals_;
  uint64_t pagedSeconds_ = 0;
  uint32_t tod_[TIME_OF_DAY_COUNT] = {};
  uint32_t dow_[7] = {};
  uint32_t lastDaysSeconds_[RECENT_DAYS] = {};
  // Days in log order: a day newer than lastDay_ extends or restarts the run. A line dated late
  // (older than lastDay_) counts through the history ring, which does not care about order.
  int32_t lastDay_ = NO_DAY;
  uint32_t run_ = 0;
  uint32_t longestRun_ = 0;
  uint32_t trackedDays_ = 0;  // distinct dated days, counted as the log grows
  // Ring of HISTORY_DAYS bits, bit (day % HISTORY_DAYS), covering the days up to
  // historyTop_: today when the clock reads 2000 or later, else the newest dated day
  // (then one session dated in the future moves the anchor and clears older days).
  uint8_t ring_[HISTORY_BYTES] = {};
  int32_t historyTop_ = NO_DAY;
  uint8_t finished_[MAX_FINISHED_BOOKS][16] = {};  // sorted 16-byte doc ids
  size_t finishedCount_ = 0;
};

}  // namespace StatsMath

#endif
