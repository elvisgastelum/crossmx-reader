#if CROSSMX_READING_STATS

#include "ClockSetModel.h"

#include <HalClock.h>
#include <I18n.h>

#include <cstdio>
#include <ctime>

#include "readingstats/ClockDisplay.h"

namespace clockSet {

namespace {
int wrap(int value, int lo, int hi) {
  const int span = hi - lo + 1;
  return lo + ((value - lo) % span + span) % span;
}
}  // namespace

bool isLeapYear(int year) { return (year % 4 == 0 && year % 100 != 0) || year % 400 == 0; }

int daysInMonth(int year, int month) {
  static constexpr int DAYS[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  if (month < 1 || month > 12) return 0;
  return (month == 2 && isLeapYear(year)) ? 29 : DAYS[month - 1];
}

bool validDate(int year, int month, int day) {
  if (year < MIN_YEAR || year > MAX_YEAR) return false;
  return day >= 1 && day <= daysInMonth(year, month);
}

Fields defaults() { return Fields{MIN_YEAR, 1, 1, 12, 0}; }

Fields current() {
  struct tm tm{};
  if (!clockDisplay::localTime(tm)) return defaults();
  const Fields now{tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min};
  if (!validDate(now.year, now.month, now.day)) return defaults();
  return now;
}

bool toUtc(const Fields& local, int64_t& utc) {
  if (!validDate(local.year, local.month, local.day)) return false;
  if (local.hour < 0 || local.hour > 23 || local.minute < 0 || local.minute > 59) return false;
  struct tm tm{};
  tm.tm_year = local.year - 1900;
  tm.tm_mon = local.month - 1;
  tm.tm_mday = local.day;
  tm.tm_hour = local.hour;
  tm.tm_min = local.minute;
  tm.tm_isdst = -1;
  const time_t t = mktime(&tm);
  if (t == static_cast<time_t>(-1)) return false;
  utc = static_cast<int64_t>(t);
  return true;
}

bool toLocal(int64_t utc, Fields& out) {
  const time_t t = static_cast<time_t>(utc);
  struct tm tm{};
  if (localtime_r(&t, &tm) == nullptr) return false;
  out = Fields{tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min};
  return true;
}

void step(Fields& fields, Field field, int delta) {
  switch (field) {
    case Field::HOUR:
      fields.hour = wrap(fields.hour + delta, 0, 23);
      break;
    case Field::MINUTE:
      fields.minute = wrap(fields.minute + delta, 0, 59);
      break;
    case Field::DAY:
      fields.day = wrap(fields.day + delta, 1, 31);
      break;
    case Field::MONTH:
      fields.month = wrap(fields.month + delta, 1, 12);
      break;
    case Field::YEAR:
      fields.year = wrap(fields.year + delta, MIN_YEAR, MAX_YEAR);
      break;
  }
}

Applied applied(manualClock::Set outcome, size_t held) {
  Applied result;
  switch (outcome) {
    case manualClock::Set::SET:
      if (held > 0) {
        result.note = SetNote::DATED;
        result.dated = static_cast<uint32_t>(held);
      } else {
        result.note = SetNote::SET;
      }
      break;
    case manualClock::Set::REJECTED:
      result.note = SetNote::REJECTED;
      break;
    case manualClock::Set::FAILED:
      result.note = SetNote::FAILED;
      break;
    case manualClock::Set::HELD_FAILED:
      result.note = SetNote::HELD_FAILED;
      break;
  }
  return result;
}

CheckInfo checkNote(bool hasResult, const manualClock::CheckResult& result) {
  CheckInfo info;
  if (!hasResult) return info;
  if (result.outcome == manualClock::Outcome::ACCEPTED) {
    info.note = CheckNote::ACCEPTED;
  } else if (result.outcome == manualClock::Outcome::CORRECTED) {
    const int64_t diff = result.diff < 0 ? -result.diff : result.diff;
    const int64_t minutes = (diff + 30) / 60;
    info.note = CheckNote::CORRECTED;
    info.hours = static_cast<uint32_t>(minutes / 60);
    info.minutes = static_cast<uint32_t>(minutes % 60);
  }
  return info;
}

bool syncRowTime(char* buf, size_t bufSize, bool use12Hour, bool chipSynced) {
  int64_t manual = 0;
  if (halClock.isAvailable() && !chipSynced && !manualClock::now(manual)) return false;
  return clockDisplay::formatTime(buf, bufSize, use12Hour);
}

void formatNote(char* buf, size_t bufSize, const Applied& applied, bool hasCheck,
                const manualClock::CheckResult& check) {
  if (bufSize == 0) return;
  buf[0] = '\0';
  switch (applied.note) {
    case SetNote::SET:
      snprintf(buf, bufSize, "%s", tr(STR_RS_CLOCK_SET_DONE));
      return;
    case SetNote::DATED:
      snprintf(buf, bufSize, tr(STR_RS_CLOCK_SET_DATED), static_cast<unsigned>(applied.dated));
      return;
    case SetNote::REJECTED:
      snprintf(buf, bufSize, "%s", tr(STR_RS_CLOCK_SET_REJECTED));
      return;
    case SetNote::FAILED:
      snprintf(buf, bufSize, "%s", tr(STR_RS_CLOCK_SET_FAILED));
      return;
    case SetNote::HELD_FAILED:
      snprintf(buf, bufSize, "%s", tr(STR_RS_CLOCK_SET_HELD_FAILED));
      return;
    case SetNote::NONE:
      break;
  }
  const CheckInfo info = checkNote(hasCheck, check);
  if (info.note == CheckNote::ACCEPTED) {
    snprintf(buf, bufSize, "%s", tr(STR_RS_CLOCK_CHECK_ACCEPTED));
  } else if (info.note == CheckNote::CORRECTED) {
    char span[16];
    if (info.hours > 0) {
      snprintf(span, sizeof(span), tr(STR_RS_DURATION_HM), static_cast<unsigned>(info.hours),
               static_cast<unsigned>(info.minutes));
    } else {
      snprintf(span, sizeof(span), tr(STR_RS_DURATION_M), static_cast<unsigned>(info.minutes));
    }
    snprintf(buf, bufSize, tr(STR_RS_CLOCK_CHECK_CORRECTED), span);
  }
}

}  // namespace clockSet

#endif
