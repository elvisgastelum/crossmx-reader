#pragma once

#if CROSSMX_READING_STATS
#include <cstddef>
#include <cstdint>

#include "readingstats/StatsCache.h"
#include "readingstats/StatsMath.h"

// Text and order of the Finished Books list and the Book Stats rows. Pure: no
// file, clock, renderer or heap access, so the host test calls it directly.
// Strings come from I18n and DateFormat in the current language.
namespace readingstats {

// Books finished on any reader. Not known when the book cache cannot be read. othersLeftOut: this reader's books only,
// although the account has another reader; the screen says so.
struct FinishedTotals {
  bool known = false;
  uint32_t total = 0;
  uint32_t thisYear = 0;
  bool othersLeftOut = false;
};

namespace finished {

// Rows the list keeps: the newest finished books. Same bound as the finished-book
// keys of StatsMath, so one more row is never a different book counted twice.
constexpr size_t kMaxRows = StatsMath::MAX_FINISHED_BOOKS;
// A title cut here ends with "…"; the list shortens it further to its width.
constexpr size_t kTitleBytes = 64;
// "30 sep, 99999 días, 1193046 h 28 min" (the longest duration) is 38 bytes with its NUL.
constexpr size_t kDetailBytes = 40;
// "Septiembre de 2026 · 256" is 26 bytes with its NUL.
constexpr size_t kHeadingBytes = 48;
constexpr size_t kSummaryBytes = 96;
// Book Stats values; same size as PagedStatsView::kValueBytes.
constexpr size_t kValueBytes = 32;
constexpr size_t kMaxStatRows = 6;
constexpr size_t kWeekLabelBytes = 8;

// One list row, formatted once when the list is built.
struct ListRow {
  int32_t finishDay;   // sort key; StatsMath::NO_DAY when the finishing session is undated
  uint32_t bookIndex;  // StatsCache::readBook index, also the tie break
  char title[kTitleBytes];
  char detail[kDetailBytes];  // the row subtitle
};

// True when book a lists before book b: newer finish day first, undated finishes
// last, and on the same day the book that came later in the log first.
constexpr bool listsBefore(const int32_t dayA, const uint32_t indexA, const int32_t dayB, const uint32_t indexB) {
  if (dayA != dayB) {
    if (dayA == StatsMath::NO_DAY) return false;
    if (dayB == StatsMath::NO_DAY) return true;
    return dayA > dayB;
  }
  return indexA > indexB;
}

// Inserts row into rows[0..count), which stays newest first, and returns the new
// count. When count == capacity the oldest row is dropped, which may be row itself.
size_t insertNewestFirst(ListRow* rows, size_t count, size_t capacity, const ListRow& row);

// Fills a list row for the book at index. datesKnown: the time is known (readingstats::datesKnown).
// The detail is "Dec 21, 3 days, 2h 35m": finish date, days to finish, reading time. A part is left out
// when unknown: the date and the days without a clock, the time when showTime is false.
void makeListRow(const StatsCache::Book& book, uint32_t index, bool datesKnown, ListRow& out, bool showTime = true);

// Month groups of rows[0..count), which insertNewestFirst keeps newest first, so a group is contiguous.
// Returns the rows of the group that starts at index, or 0 when index is inside a group. Undated rows
// are one group, the last. Only listed rows count: with a full list the oldest month can have more books.
size_t monthGroupSize(const ListRow* rows, size_t count, size_t index);
// Heading of the group a finish day belongs to: "December 2026 · 3", or "No date · 3" for NO_DAY.
bool formatMonthHeading(char* out, size_t size, int32_t finishDay, size_t books);

// Book title, or "Untitled book" when it is empty: never the document hash, which means
// nothing to the reader. Longer text is cut at a UTF-8 boundary and ends with "…".
void copyTitle(char* out, size_t size, const char* title);

// "7 books · 5 this year" when the current year is known (currentYear > 0),
// else "7 finished". STR_RS_NEWEST_FIRST is left out: in Spanish it pushes the
// line past the narrowest list row (FinishedBooksFitTest).
bool formatSummary(char* out, size_t size, uint32_t finished, uint32_t finishedThisYear, int currentYear);
// Ends a formatSummary() text after its books ("7 books") and returns the rest ("5 this year"),
// or nullptr when it has no year part.
const char* splitSummary(char* summary);

// Calendar year of a day number; 0 for NO_DAY.
int yearOfDay(int32_t day);
// Month of a day number, 1..12; 0 for NO_DAY.
int monthOfDay(int32_t day);
// Day of the month, 1..31; 0 for NO_DAY.
int dayOfMonth(int32_t day);
// DateFormat long date of a day number. False, with an empty string, for NO_DAY.
bool formatDay(char* out, size_t size, int32_t day);
// ISO 8601 week number (1..53) of the week that starts on monday.
unsigned isoWeek(int32_t monday);
// Days from the first dated session to the finishing one, at least 1.
// 0 when either day is unknown.
uint32_t daysToFinish(int32_t firstDay, int32_t finishDay);

struct StatRow {
  const char* label;  // tr() text
  char value[kValueBytes];
  // Show the value on its own line under the label. Set for dates: a Spanish long
  // date ("30 de septiembre de 2026") is wider than the view's value column.
  bool valueBelow;
};

// Book Stats content. Always the same six rows: Started, Finished, Days to Finish, Reading Time,
// Sessions, Avg Session. An unknown value reads "--"; dates and the day count are unknown until the
// time is known (trusted or estimated), and so is the week chart.
struct BookStatsRows {
  StatRow rows[kMaxStatRows];
  uint8_t count = 0;
  // Minutes per Week chart, oldest week first, from the first week with reading
  // to the book's newest week. 0 weeks: no chart.
  uint8_t weeks = 0;
  uint32_t weekMinutes[StatsCache::BOOK_WEEKS] = {};
  char weekLabels[StatsCache::BOOK_WEEKS][kWeekLabelBytes] = {};
};

void buildBookStats(const StatsCache::Book& book, bool datesKnown, BookStatsRows& out);

}  // namespace finished
}  // namespace readingstats
#endif
