#if CROSSMX_READING_STATS
#include "BookStatsModel.h"

#include <I18n.h>
#include <Logging.h>
#include <Utf8.h>
#include <strings.h>

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "readingstats/SessionLogReader.h"

namespace readingstats {
namespace bookStats {
namespace {

using StatsMath::NO_DAY;

uint32_t addCapped(const uint32_t a, const uint32_t b) { return b > UINT32_MAX - a ? UINT32_MAX : a + b; }

void buildDaily(const int32_t firstDay, const int32_t lastDay, const uint32_t (&local)[kMaxDailyDays],
                const statsParsers::BookActivity* days, Chart& out) {
  uint32_t server[kMaxDailyDays] = {};
  for (uint16_t i = 0; days != nullptr && i < days->dayCount && i < statsParsers::MAX_BOOK_DAYS; i++) {
    const statsParsers::BookDay& day = days->days[i];
    if (day.day < firstDay || day.day - firstDay >= kMaxDailyDays) continue;
    uint32_t& slot = server[day.day - firstDay];
    slot = addCapped(slot, day.seconds);
  }
  out.daily = true;
  bool reading = false;
  for (int32_t i = 0; i <= lastDay - firstDay; i++) {
    const uint32_t seconds = std::max(local[i], server[i]);
    reading = reading || seconds > 0;
    if (!reading) continue;
    out.minutes[out.count] = seconds / 60;
    snprintf(out.labels[out.count], sizeof(out.labels[0]), "%d", finished::dayOfMonth(firstDay + i));
    out.count++;
  }
}

}  // namespace

DayRange readingDays(const StatsCache::Book& book, const statsParsers::BookActivity* days) {
  // Another reader may have finished the book later, without its days being cached.
  DayRange range{book.firstDay, std::max(book.lastDay, book.finishDay)};
  for (uint16_t i = 0; days != nullptr && i < days->dayCount && i < statsParsers::MAX_BOOK_DAYS; i++) {
    const statsParsers::BookDay& day = days->days[i];
    if (day.day < 0 || day.seconds == 0) continue;
    if (range.first == NO_DAY || day.day < range.first) range.first = day.day;
    if (range.last == NO_DAY || day.day > range.last) range.last = day.day;
  }
  return range;
}

bool scanDays(const char* document, const uint32_t sessions, const int32_t firstDay,
              uint32_t (&seconds)[kMaxDailyDays]) {
  std::fill(seconds, seconds + kMaxDailyDays, 0u);
  SessionLogReader reader;
  if (!reader.open(0)) return false;
  SessionLogReader::Session session;
  uint32_t seen = 0;
  while (seen < sessions && reader.next(session)) {
    if (strcasecmp(session.doc, document) != 0) continue;
    seen++;
    const int32_t day = StatsMath::localDay(session.start, session.utcOffsetMinutes);
    if (day == NO_DAY || day < firstDay || day - firstDay >= kMaxDailyDays) continue;
    seconds[day - firstDay] = addCapped(seconds[day - firstDay], session.seconds);
  }
  return !reader.failed();
}

void buildChart(const StatsCache::Book& book, const uint32_t localSessions, const statsParsers::BookActivity* days,
                const finished::BookStatsRows& rows, const bool datesKnown, Chart& out) {
  out.daily = false;
  out.count = 0;
  if (!datesKnown || localSessions == 0) return;

  const DayRange range = readingDays(book, days);
  if (isDaily(range)) {
    uint32_t local[kMaxDailyDays];
    if (scanDays(book.doc, localSessions, range.first, local)) {
      buildDaily(range.first, range.last, local, days, out);
      return;
    }
    LOG_ERR("RSBOOK", "Session log unreadable: chart per week");
  }
  for (uint8_t i = 0; i < rows.weeks; i++) {
    out.minutes[i] = rows.weekMinutes[i];
    memcpy(out.labels[i], rows.weekLabels[i], sizeof(out.labels[i]));
  }
  out.count = rows.weeks;
}

void buildHead(const StatsCache::Book& book, const bool isFinished, const char* author, Head& out) {
  // Never the document hash: it means nothing to the reader.
  finished::copyTitle(out.title, sizeof(out.title), book.title[0] != '\0' ? book.title : tr(STR_RS_UNTITLED_BOOK), "");
  size_t length = author != nullptr ? strlen(author) : 0;
  if (length >= sizeof(out.author)) {
    length = static_cast<size_t>(utf8SafeTruncateBuffer(author, static_cast<int>(sizeof(out.author) - 1)));
  }
  if (length > 0) memcpy(out.author, author, length);
  out.author[length] = '\0';
  out.percent = isFinished ? 100 : static_cast<uint8_t>(std::min(book.lastToBp / 100, 100));
}

}  // namespace bookStats
}  // namespace readingstats
#endif
