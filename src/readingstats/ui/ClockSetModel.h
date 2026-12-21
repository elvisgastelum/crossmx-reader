#pragma once

#if CROSSMX_READING_STATS

#include <cstddef>
#include <cstdint>

#include "readingstats/power/DriftLog.h"
#include "readingstats/time/ManualClock.h"

// Host-testable logic behind the Clock screen: date checks, local time to UTC, field stepping and the notes.
namespace clockSet {

constexpr int MIN_YEAR = 2025;  // the timeState plausible window
constexpr int MAX_YEAR = 2099;

bool isLeapYear(int year);
int daysInMonth(int year, int month);          // 0 when month is outside 1..12
bool validDate(int year, int month, int day);  // false also for a year outside MIN_YEAR..MAX_YEAR

struct Fields {
  int year;
  int month;
  int day;
  int hour;
  int minute;
};  // local wall time

Fields defaults();  // MIN_YEAR-01-01 12:00
Fields current();   // clockDisplay::localTime (manual offset applied), or defaults() when no or invalid date

// Local wall time under the active TZ (the TZ env timezones::applyToClock sets) to UTC: mktime with tm_isdst -1,
// seconds 0. False for an invalid date or field, or when mktime fails.
bool toUtc(const Fields& local, int64_t& utc);
bool toLocal(int64_t utc, Fields& out);  // localtime_r

enum class Field : uint8_t { HOUR, MINUTE, DAY, MONTH, YEAR };
// Steps one field by delta, wrapping inside its range: hour 0..23, minute 0..59, day 1..31, month 1..12,
// year MIN_YEAR..MAX_YEAR. Day wraps at 31 in every month; validDate decides on save.
void step(Fields& fields, Field field, int delta);

// What a manual set did, for the note on the Clock screen.
enum class SetNote : uint8_t { NONE, SET, DATED, REJECTED, FAILED, HELD_FAILED };
struct Applied {
  SetNote note = SetNote::NONE;
  uint32_t dated = 0;
};
// SET -> DATED when held > 0 (then dated = held), else SET. REJECTED, FAILED and HELD_FAILED map 1:1 (dated 0).
Applied applied(manualClock::Set outcome, size_t held);

// The last check note. NONE when there is no result, or it is PENDING or UNCHECKED. CORRECTED carries |diff|
// rounded to the nearest minute, split into hours and minutes.
enum class CheckNote : uint8_t { NONE, ACCEPTED, CORRECTED };
struct CheckInfo {
  CheckNote note = CheckNote::NONE;
  uint32_t hours = 0;
  uint32_t minutes = 0;
};
CheckInfo checkNote(bool hasResult, const manualClock::CheckResult& result);

// The Clock screen note: the applied set result when there is one, else the last check note, else "". Always
// terminated; the text is cut to bufSize.
void formatNote(char* buf, size_t bufSize, const Applied& applied, bool hasCheck,
                const manualClock::CheckResult& check);

// The usage lines under the Clock screen note, from the clock log: the last sync (with how far the clock was off
// and its rate when known) and the last sleep's battery use. A line without data is left out; "" when there is
// none. Lines are joined by '\n'. Always terminated; when both do not fit, the second is dropped.
void formatUsage(char* buf, size_t bufSize, const driftLog::Summary& summary, bool use12Hour);

// The time the Sync clock now row and the sync result show: clockDisplay::formatTime, i.e. the time-state known-now
// with the manual offset applied. On the X4 with the clock policy off, an estimated time (the last-known one after a
// battery sleep) is "Not Set"; with it on, the row reads "--:--" after a cut and carries a "~" like the clock.
// On a chip board without a manual offset in effect (manualClock::now false) the time shows only once the chip was
// synced (chipSynced). False means "Not Set".
bool syncRowTime(char* buf, size_t bufSize, bool use12Hour, bool chipSynced);

}  // namespace clockSet

#endif
