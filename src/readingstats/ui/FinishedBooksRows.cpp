#if CROSSMX_READING_STATS
#include "FinishedBooksRows.h"

#include <I18n.h>
#include <Utf8.h>

#include <cstdio>
#include <cstring>
#include <ctime>

#include "readingstats/DateFormat.h"

namespace readingstats {
namespace finished {
namespace {

// Day 0 of StatsMath is 2000-01-01; its midnight read as UTC gives the calendar date.
constexpr int64_t kDayZeroUnix = SessionLogReader::MIN_DATED_START;
constexpr int64_t kSecondsPerDay = 86400;
static_assert(sizeof(time_t) >= 8, "day numbers reach 2099");

constexpr char kSeparator[] = " \xC2\xB7 ";   // " · "
constexpr char kEllipsis[] = "\xE2\x80\xA6";  // "…"

bool calendarDate(const int32_t day, tm& out) {
  if (day < 0) return false;
  const time_t at = static_cast<time_t>(kDayZeroUnix + int64_t{day} * kSecondsPerDay);
  return gmtime_r(&at, &out) != nullptr;
}

// Appends text at out[len]; keeps out NUL-terminated and cuts at a UTF-8 boundary.
size_t append(char* out, const size_t size, size_t len, const char* text) {
  if (len + 1 >= size) return len;
  const size_t room = size - 1 - len;
  size_t n = strlen(text);
  if (n > room) n = static_cast<size_t>(utf8SafeTruncateBuffer(text, static_cast<int>(room)));
  memcpy(out + len, text, n);
  len += n;
  out[len] = '\0';
  return len;
}

void appendPart(ListRow& row, const char* text) {
  size_t len = strlen(row.detail);
  if (len > 0) len = append(row.detail, sizeof(row.detail), len, ", ");
  append(row.detail, sizeof(row.detail), len, text);
}

// Counts months, so equal keys are the same month of the same year. -1 for NO_DAY.
int monthKey(const int32_t day) {
  tm date{};
  return calendarDate(day, date) ? date.tm_year * 12 + date.tm_mon : -1;
}

StatRow* nextRow(BookStatsRows& out, const char* label) {
  if (out.count >= kMaxStatRows) return nullptr;
  StatRow& row = out.rows[out.count++];
  row.label = label;
  row.value[0] = '\0';
  row.valueBelow = false;
  return &row;
}

void addUnknownRow(BookStatsRows& out, const char* label) {
  if (StatRow* row = nextRow(out, label)) snprintf(row->value, sizeof(row->value), "--");
}

void addNumberRow(BookStatsRows& out, const char* label, const uint32_t value) {
  if (StatRow* row = nextRow(out, label)) snprintf(row->value, sizeof(row->value), "%u", static_cast<unsigned>(value));
}

void addDurationRow(BookStatsRows& out, const char* label, const uint32_t seconds) {
  if (StatRow* row = nextRow(out, label)) DateFormat::formatDuration(row->value, sizeof(row->value), seconds);
}

void addDayRow(BookStatsRows& out, const char* label, const int32_t day) {
  char date[kValueBytes];
  if (!formatDay(date, sizeof(date), day)) {
    addUnknownRow(out, label);
    return;
  }
  if (StatRow* row = nextRow(out, label)) {
    memcpy(row->value, date, sizeof(row->value));
    row->valueBelow = true;
  }
}

void buildWeeks(const StatsCache::Book& book, BookStatsRows& out) {
  out.weeks = 0;
  if (book.newestWeek == StatsMath::NO_DAY) return;
  size_t first = 0;
  while (first < StatsCache::BOOK_WEEKS && book.weekSeconds[first] == 0) first++;
  for (size_t i = first; i < StatsCache::BOOK_WEEKS; i++) {
    const int32_t monday = book.newestWeek - static_cast<int32_t>(7 * (StatsCache::BOOK_WEEKS - 1 - i));
    out.weekMinutes[out.weeks] = book.weekSeconds[i] / 60;
    snprintf(out.weekLabels[out.weeks], kWeekLabelBytes, tr(STR_RS_WEEK_SHORT), isoWeek(monday));
    out.weeks++;
  }
}

}  // namespace

size_t insertNewestFirst(ListRow* rows, size_t count, const size_t capacity, const ListRow& row) {
  if (capacity == 0) return 0;
  size_t at = count;
  while (at > 0 && listsBefore(row.finishDay, row.bookIndex, rows[at - 1].finishDay, rows[at - 1].bookIndex)) at--;
  if (at >= capacity) return count;  // older than every kept row
  if (count == capacity) count--;    // drop the oldest
  memmove(rows + at + 1, rows + at, (count - at) * sizeof(ListRow));
  rows[at] = row;
  return count + 1;
}

void copyTitle(char* out, const size_t size, const char* title) {
  if (size == 0) return;
  const char* text = title != nullptr && title[0] != '\0' ? title : tr(STR_RS_UNTITLED_BOOK);
  const size_t len = strlen(text);
  if (len < size) {
    memcpy(out, text, len + 1);
    return;
  }
  out[0] = '\0';
  if (size <= sizeof(kEllipsis)) return;
  const size_t keep = static_cast<size_t>(utf8SafeTruncateBuffer(text, static_cast<int>(size - sizeof(kEllipsis))));
  memcpy(out, text, keep);
  memcpy(out + keep, kEllipsis, sizeof(kEllipsis));
}

void makeListRow(const StatsCache::Book& book, const uint32_t index, const bool datesKnown, ListRow& out,
                 const bool showTime) {
  out.finishDay = book.finishDay;
  out.bookIndex = index;
  copyTitle(out.title, sizeof(out.title), book.title);

  out.detail[0] = '\0';
  char part[24];
  tm date{};
  if (datesKnown && calendarDate(book.finishDay, date) &&
      DateFormat::formatShortDate(part, sizeof(part), static_cast<uint8_t>(date.tm_mon + 1),
                                  static_cast<uint8_t>(date.tm_mday))) {
    appendPart(out, part);
  }
  const uint32_t days = datesKnown ? daysToFinish(book.firstDay, book.finishDay) : 0;
  if (days > 0) {
    snprintf(part, sizeof(part), tr(STR_RS_DAYS), static_cast<unsigned>(days));
    appendPart(out, part);
  }
  if (showTime) {
    DateFormat::formatDuration(part, sizeof(part), book.seconds);
    appendPart(out, part);
  }
}

size_t monthGroupSize(const ListRow* rows, const size_t count, const size_t index) {
  if (index >= count) return 0;
  const int key = monthKey(rows[index].finishDay);
  if (index > 0 && monthKey(rows[index - 1].finishDay) == key) return 0;
  size_t end = index + 1;
  while (end < count && monthKey(rows[end].finishDay) == key) end++;
  return end - index;
}

bool formatMonthHeading(char* out, const size_t size, const int32_t finishDay, const size_t books) {
  if (size == 0) return false;
  char month[kHeadingBytes];
  tm date{};
  if (!calendarDate(finishDay, date)) {
    snprintf(month, sizeof(month), "%s", tr(STR_RS_NO_DATE));
  } else if (!DateFormat::formatMonthYear(month, sizeof(month), static_cast<uint16_t>(date.tm_year + 1900),
                                          static_cast<uint8_t>(date.tm_mon + 1))) {
    out[0] = '\0';
    return false;
  }
  // Spanish month names are lowercase inside a date; a heading starts with a capital.
  if (month[0] >= 'a' && month[0] <= 'z') month[0] = static_cast<char>(month[0] - 'a' + 'A');
  const int written = snprintf(out, size, "%s%s%u", month, kSeparator, static_cast<unsigned>(books));
  return written >= 0 && static_cast<size_t>(written) < size;
}

bool formatSummary(char* out, const size_t size, const uint32_t finished, const uint32_t finishedThisYear,
                   const int currentYear) {
  if (size == 0) return false;
  const int written = currentYear > 0
                          ? snprintf(out, size, tr(STR_RS_FINISHED_SUMMARY), static_cast<unsigned>(finished),
                                     static_cast<unsigned>(finishedThisYear))
                          : snprintf(out, size, tr(STR_RS_FINISHED_SHORT), static_cast<unsigned>(finished));
  if (written < 0) {
    out[0] = '\0';
    return false;
  }
  return static_cast<size_t>(written) < size;
}

const char* splitSummary(char* summary) {
  char* separator = strstr(summary, kSeparator);
  if (separator == nullptr) return nullptr;
  *separator = '\0';
  return separator + strlen(kSeparator);
}

int yearOfDay(const int32_t day) {
  tm date{};
  return calendarDate(day, date) ? date.tm_year + 1900 : 0;
}

int monthOfDay(const int32_t day) {
  tm date{};
  return calendarDate(day, date) ? date.tm_mon + 1 : 0;
}

int dayOfMonth(const int32_t day) {
  tm date{};
  return calendarDate(day, date) ? date.tm_mday : 0;
}

bool formatDay(char* out, const size_t size, const int32_t day) {
  if (size > 0) out[0] = '\0';
  tm date{};
  if (!calendarDate(day, date)) return false;
  return DateFormat::formatLongDate(out, size, static_cast<uint16_t>(date.tm_year + 1900),
                                    static_cast<uint8_t>(date.tm_mon + 1), static_cast<uint8_t>(date.tm_mday));
}

unsigned isoWeek(const int32_t monday) {
  // An ISO week belongs to the year of its Thursday and counts from that year's first Thursday.
  tm thursday{};
  if (!calendarDate(monday + 3, thursday)) return 0;
  return static_cast<unsigned>(thursday.tm_yday / 7 + 1);
}

uint32_t daysToFinish(const int32_t firstDay, const int32_t finishDay) {
  if (firstDay == StatsMath::NO_DAY || finishDay == StatsMath::NO_DAY || finishDay < firstDay) return 0;
  const uint32_t days = static_cast<uint32_t>(finishDay - firstDay);
  return days > 0 ? days : 1;
}

void buildBookStats(const StatsCache::Book& book, const bool datesKnown, BookStatsRows& out) {
  out.count = 0;
  out.weeks = 0;
  // Never synced, session times are not real times: no dates, no week chart.
  addDayRow(out, tr(STR_RS_STARTED), datesKnown ? book.firstDay : StatsMath::NO_DAY);
  addDayRow(out, tr(STR_RS_FINISHED), datesKnown ? book.finishDay : StatsMath::NO_DAY);
  const uint32_t days = datesKnown ? daysToFinish(book.firstDay, book.finishDay) : 0;
  if (days > 0) {
    addNumberRow(out, tr(STR_RS_DAYS_TO_FINISH), days);
  } else {
    addUnknownRow(out, tr(STR_RS_DAYS_TO_FINISH));
  }
  addDurationRow(out, tr(STR_RS_READING_TIME), book.seconds);
  addNumberRow(out, tr(STR_RS_SESSIONS), book.sessions);
  if (book.sessions > 0) {
    addDurationRow(out, tr(STR_RS_AVG_SESSION), book.seconds / book.sessions);
  } else {
    addUnknownRow(out, tr(STR_RS_AVG_SESSION));
  }
  if (datesKnown) buildWeeks(book, out);
}

}  // namespace finished
}  // namespace readingstats
#endif
