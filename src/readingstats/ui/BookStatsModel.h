#pragma once

#if CROSSMX_READING_STATS
#include <cstddef>
#include <cstdint>

#include "FinishedBooksRows.h"
#include "PagedStatsView.h"
#include "readingstats/StatsCache.h"
#include "readingstats/sync/StatsParsers.h"

// The Book Stats title block and chart. No renderer or clock access; only
// scanDays reads a file (the session log), so host tests can call all of it.
namespace readingstats {
namespace bookStats {

// A book read over at most this many calendar days, first and last reading day
// both counted, gets a bar per day; a longer one a bar per week.
constexpr uint8_t kMaxDailyDays = 14;
static_assert(kMaxDailyDays >= StatsCache::BOOK_WEEKS, "the chart arrays hold the weeks too");
constexpr size_t kAuthorBytes = 96;

struct DayRange {
  int32_t first = StatsMath::NO_DAY;
  int32_t last = StatsMath::NO_DAY;
};

constexpr bool isDaily(const DayRange& range) {
  return range.first != StatsMath::NO_DAY && range.last >= range.first && range.last - range.first < kMaxDailyDays;
}

// First and last day of the book: its reading days, its finish day and, when given, its server days.
DayRange readingDays(const StatsCache::Book& book, const statsParsers::BookActivity* days);

// Seconds per day of one document in the session log: seconds[N] is day
// firstDay + N, dated like StatsCache. sessions: this reader's session count of
// the book; the scan stops once it has seen them all. False when the log cannot
// be read. Heap: SessionLogReader's line and one parsed line at a time.
bool scanDays(const char* document, uint32_t sessions, int32_t firstDay, uint32_t (&seconds)[kMaxDailyDays]);

// Oldest bar first, from the first day or week with reading. count 0: no chart.
struct Chart {
  bool daily = false;
  uint8_t count = 0;
  uint32_t minutes[kMaxDailyDays] = {};
  char labels[kMaxDailyDays][finished::kWeekLabelBytes] = {};  // day of the month, or week
};

// book: the merged book. localSessions: this reader's own sessions of it, 0 for
// a book only the server knows, which has no chart. days: the server's per-book
// days or nullptr; a day counts the larger of them and the log, because they
// include this reader's uploads. rows: the book's Book Stats rows, whose weeks
// make the weekly chart, also used when the log cannot be read.
void buildChart(const StatsCache::Book& book, uint32_t localSessions, const statsParsers::BookActivity* days,
                const finished::BookStatsRows& rows, bool datesKnown, Chart& out);

struct Head {
  char title[PagedStatsView::kLabelBytes];  // cut here with "…", not silently by the view
  char author[kAuthorBytes];                // empty when unknown
  uint8_t percent;                          // 100 when finished
};

void buildHead(const StatsCache::Book& book, bool isFinished, const char* author, Head& out);

}  // namespace bookStats
}  // namespace readingstats
#endif
