#if CROSSMX_READING_STATS
#include "StatsMerge.h"

#include <I18n.h>
#include <Memory.h>
#include <strings.h>

#include <algorithm>
#include <cstdio>

namespace StatsMerge {
namespace {

using StatsMath::NO_DAY;
namespace rsf = readingstats::finished;

constexpr char kSeparator[] = " \xC2\xB7 ";  // " · "

// Local day of a server Unix time, dated like the session log; NO_DAY for 0 (absent).
int32_t dayOf(const uint32_t unixSeconds) {
  if (unixSeconds == 0) return NO_DAY;
  return StatsMath::localDay(unixSeconds, StatsMath::utcOffsetMinutesAt(unixSeconds));
}

int32_t earlierDay(const int32_t a, const int32_t b) {
  if (a == NO_DAY) return b;
  if (b == NO_DAY) return a;
  return std::min(a, b);
}

uint32_t addCapped(const uint32_t a, const uint32_t b) { return b > UINT32_MAX - a ? UINT32_MAX : a + b; }

// Days of the overview's history the server set; bit N is anchorDay - N.
uint32_t historyDays(const statsParsers::Overview& overview) {
  if (overview.anchorDay == NO_DAY) return 0;
  return std::min<uint32_t>(overview.days, uint32_t{overview.historyBytes} * 8);
}

bool serverRead(const statsParsers::Overview& overview, const int32_t day) {
  if (day < 0 || day > overview.anchorDay) return false;
  const uint32_t back = static_cast<uint32_t>(overview.anchorDay - day);
  if (back >= historyDays(overview)) return false;
  return (overview.history[back / 8] >> (back % 8)) & 1;
}

struct DayRuns {
  uint32_t count = 0;    // distinct days
  uint32_t longest = 0;  // longest run of consecutive days
  uint32_t current = 0;  // run ending today, or yesterday while today is unread
};

// Walks the union of the local reading days and the server history up to today, oldest first.
DayRuns joinDays(const StatsCache::Summary& local, const statsParsers::Overview& overview, const int32_t today) {
  DayRuns runs;
  const uint32_t serverDays = historyDays(overview);
  size_t li = 0;
  uint32_t back = serverDays;  // server days are walked from back - 1 down to 0
  int32_t prev = NO_DAY;
  uint32_t run = 0;
  for (;;) {
    while (back > 0 && !serverRead(overview, overview.anchorDay - static_cast<int32_t>(back - 1))) back--;
    const int32_t serverDay = back > 0 ? overview.anchorDay - static_cast<int32_t>(back - 1) : NO_DAY;
    const int32_t ownDay = li < local.dayCount ? local.days[li] : NO_DAY;
    int32_t day;
    if (ownDay == NO_DAY && serverDay == NO_DAY) break;
    if (serverDay == NO_DAY || (ownDay != NO_DAY && ownDay <= serverDay)) {
      day = ownDay;
      li++;
      if (day == serverDay) back--;
    } else {
      day = serverDay;
      back--;
    }
    if (day > today) break;  // both lists are ascending
    if (day == prev) continue;
    run = prev != NO_DAY && day == prev + 1 ? run + 1 : 1;
    runs.longest = std::max(runs.longest, run);
    runs.count++;
    prev = day;
  }
  if (prev != NO_DAY && (prev == today || prev == today - 1)) runs.current = run;
  return runs;
}

void copyDocument(char* out, const size_t size, const char* document) { snprintf(out, size, "%s", document); }

ServerBook* entryFor(ServerBooks& books, const char* document) {
  if (document == nullptr || document[0] == '\0') return nullptr;
  if (ServerBook* found = find(books, document)) return found;
  if (books.count >= MAX_SERVER_BOOKS) return nullptr;
  ServerBook& entry = books.books[books.count++];
  entry = ServerBook{};
  copyDocument(entry.document, sizeof(entry.document), document);
  entry.firstDay = NO_DAY;
  entry.finishDay = NO_DAY;
  return &entry;
}

// The parser keeps MAX_ACTIVITY_BOOKS books but counts them all: a cut list would hide books.
bool wholeActivity(const statsParsers::Activity& activity) { return activity.booksTotal <= activity.bookCount; }

void addBook(ServerBook& entry, const statsParsers::ActivityBook& book) {
  entry.firstDay = earlierDay(entry.firstDay, dayOf(book.startedAt));
  if (book.percentageBp >= StatsMath::FINISHED_BP) {
    entry.finished = true;
    if (entry.finishDay == NO_DAY) entry.finishDay = dayOf(book.finishedAt);
  }
}

// Seconds per Monday-first week of the server's days, into the BOOK_WEEKS weeks ending with
// the week of newest (a Monday), oldest first.
void serverWeeks(const statsParsers::BookActivity& record, const int32_t newest,
                 uint32_t (&out)[StatsCache::BOOK_WEEKS]) {
  for (uint16_t i = 0; i < record.dayCount && i < statsParsers::MAX_BOOK_DAYS; i++) {
    const statsParsers::BookDay& day = record.days[i];
    if (day.day < 0 || day.seconds == 0) continue;
    const int32_t monday = day.day - StatsMath::weekday(day.day);
    if (monday > newest) continue;
    const int32_t back = (newest - monday) / 7;
    if (back >= static_cast<int32_t>(StatsCache::BOOK_WEEKS)) continue;
    uint32_t& slot = out[StatsCache::BOOK_WEEKS - 1 - back];
    slot = addCapped(slot, day.seconds);
  }
}

void mergeWeeks(StatsCache::Book& book, const statsParsers::BookActivity& record) {
  int32_t newest = book.newestWeek;
  for (uint16_t i = 0; i < record.dayCount && i < statsParsers::MAX_BOOK_DAYS; i++) {
    const statsParsers::BookDay& day = record.days[i];
    if (day.day >= 0 && day.seconds > 0) newest = std::max(newest, day.day - StatsMath::weekday(day.day));
  }
  if (newest == NO_DAY) return;

  uint32_t merged[StatsCache::BOOK_WEEKS] = {};
  if (book.newestWeek != NO_DAY) {
    const int32_t shift = (newest - book.newestWeek) / 7;
    for (int32_t i = shift; i < static_cast<int32_t>(StatsCache::BOOK_WEEKS); i++) {
      merged[i - shift] = book.weekSeconds[i];
    }
  }
  uint32_t server[StatsCache::BOOK_WEEKS] = {};
  serverWeeks(record, newest, server);
  for (size_t i = 0; i < StatsCache::BOOK_WEEKS; i++) book.weekSeconds[i] = std::max(merged[i], server[i]);
  book.newestWeek = newest;
}

// "date · N days" without the reading time; each part only when known.
void detailWithoutTime(const StatsCache::Book& book, const bool hasClockChip, char* out, const size_t size) {
  out[0] = '\0';
  if (!hasClockChip) return;
  char date[rsf::kValueBytes];
  const bool dated = rsf::formatDay(date, sizeof(date), book.finishDay);
  const uint32_t days = rsf::daysToFinish(book.firstDay, book.finishDay);
  char dayText[24] = {};
  if (days > 0) snprintf(dayText, sizeof(dayText), tr(STR_RS_DAYS), static_cast<unsigned>(days));
  if (dated && days > 0) {
    snprintf(out, size, "%s%s%s", date, kSeparator, dayText);
  } else if (dated) {
    snprintf(out, size, "%s", date);
  } else {
    snprintf(out, size, "%s", dayText);
  }
}

}  // namespace

const char* scopeText(const Scope scope) {
  return scope == Scope::ALL_DEVICES ? tr(STR_RS_SCOPE_ALL_DEVICES) : tr(STR_RS_SCOPE_THIS_DEVICE);
}

Scope mergeRhythm(const StatsCache::Summary& local, const int32_t today, const statsParsers::Summary* summary,
                  const statsParsers::Overview* overview, StatsMath::ScreenDays& days, uint32_t& readingDays) {
  readingDays = local.readingDays;
  if (summary == nullptr || overview == nullptr || today == NO_DAY) return Scope::THIS_DEVICE;

  for (size_t i = 0; i < StatsMath::TIME_OF_DAY_COUNT; i++) days.tod[i] = std::max(days.tod[i], summary->tod[i]);
  for (size_t i = 0; i < 7; i++) days.dow[i] = std::max(days.dow[i], summary->dow[i]);

  const int32_t monday = today - StatsMath::weekday(today);
  const int32_t firstCalendarDay = monday - static_cast<int32_t>(StatsMath::CALENDAR_DAYS - 7);
  for (size_t i = 0; i < StatsMath::CALENDAR_DAYS; i++) {
    const int32_t d = firstCalendarDay + static_cast<int32_t>(i);
    if (d <= today && serverRead(*overview, d)) days.calendar[i] = 1;
  }

  const DayRuns runs = joinDays(local, *overview, today);
  uint32_t current = std::max(days.currentStreak, runs.current);
  // The server's run may start before its history window; it holds only on the same day.
  if (overview->anchorDay == today) current = std::max(current, overview->currentStreak);
  days.currentStreak = current;
  days.longestStreak = std::max({days.longestStreak, runs.longest, overview->longestStreak, current});
  readingDays = std::max({readingDays, runs.count, overview->readingDays});
  return Scope::ALL_DEVICES;
}

ServerBook* find(ServerBooks& books, const char* document) {
  if (document == nullptr) return nullptr;
  for (size_t i = 0; i < books.count; i++) {
    if (strcasecmp(books.books[i].document, document) == 0) return &books.books[i];
  }
  return nullptr;
}

bool addActivity(ServerBooks& out, const statsParsers::Activity& activity) {
  if (!wholeActivity(activity)) return false;
  for (uint16_t i = 0; i < activity.bookCount && i < statsParsers::MAX_ACTIVITY_BOOKS; i++) {
    if (ServerBook* entry = entryFor(out, activity.books[i].document)) addBook(*entry, activity.books[i]);
  }
  return true;
}

void addBookActivity(ServerBooks& out, const statsParsers::BookActivity& record) {
  ServerBook* entry = entryFor(out, record.book.document);
  if (entry == nullptr) return;
  addBook(*entry, record.book);
  entry->seconds = record.totalSeconds;
  entry->hasSeconds = true;
}

bool loadServerBooks(ServerBooks& out) {
  out.count = 0;
  {
    auto activity = makeUniqueNoThrow<statsParsers::Activity>();
    if (!activity || !StatsPull::loadActivity(*activity) || !addActivity(out, *activity)) return false;
  }
  StatsPull::Info info;
  if (!StatsPull::loadInfo(info)) return true;
  auto record = makeUniqueNoThrow<statsParsers::BookActivity>();
  if (!record) return true;  // finished state and dates still merge; times stay local
  for (size_t i = 0; i < info.bookCount; i++) {
    if (StatsPull::readBookActivity(i, *record)) addBookActivity(out, *record);
  }
  return true;
}

bool loadServerBook(const char* document, ServerBook& out, bool& found,
                    std::unique_ptr<statsParsers::BookActivity>& days) {
  found = false;
  days.reset();
  out = ServerBook{};
  copyDocument(out.document, sizeof(out.document), document);
  out.firstDay = NO_DAY;
  out.finishDay = NO_DAY;
  {
    auto activity = makeUniqueNoThrow<statsParsers::Activity>();
    if (!activity || !StatsPull::loadActivity(*activity) || !wholeActivity(*activity)) return false;
    for (uint16_t i = 0; i < activity->bookCount && i < statsParsers::MAX_ACTIVITY_BOOKS; i++) {
      if (strcasecmp(activity->books[i].document, document) == 0) {
        addBook(out, activity->books[i]);
        found = true;
        break;
      }
    }
  }
  days = makeUniqueNoThrow<statsParsers::BookActivity>();
  if (days && StatsPull::findBookActivity(document, *days)) {
    addBook(out, days->book);
    out.seconds = days->totalSeconds;
    out.hasSeconds = true;
    found = true;
  } else {
    days.reset();  // time and weeks stay local
  }
  return true;
}

bool claimLocal(ServerBooks& server, const StatsCache::Book& local) {
  ServerBook* entry = find(server, local.doc);
  if (entry == nullptr) return local.finished;
  entry->matched = true;
  return local.finished || entry->finished;
}

size_t serverOnlyFinished(const ServerBooks& server) {
  size_t count = 0;
  for (size_t i = 0; i < server.count; i++) {
    if (server.books[i].finished && !server.books[i].matched) count++;
  }
  return count;
}

void mergeBook(const StatsCache::Book& local, const ServerBook* server, const statsParsers::BookActivity* days,
               MergedBook& out) {
  out.book = local;
  out.finished = local.finished;
  out.showTime = true;
  out.showSessions = true;
  if (server == nullptr) return;

  out.finished = local.finished || server->finished;
  out.book.finished = out.finished;
  // The local finish day wins; the server dates a finish this device did not date or see.
  if (out.finished && (!local.finished || local.finishDay == NO_DAY) && server->finishDay != NO_DAY) {
    out.book.finishDay = server->finishDay;
  }
  out.book.firstDay = earlierDay(local.firstDay, server->firstDay);

  if (server->hasSeconds) {
    uint32_t dated = 0;
    for (const uint32_t s : local.tod) dated = addCapped(dated, s);
    const uint32_t undated = local.seconds > dated ? local.seconds - dated : 0;
    const uint32_t total = addCapped(server->seconds, undated);
    if (total > local.seconds) {
      out.book.seconds = total;
      out.showSessions = false;  // other devices' sessions are not counted here
    }
  }
  if (days != nullptr) mergeWeeks(out.book, *days);
}

void serverOnlyBook(const ServerBook& server, MergedBook& out) {
  out.book = StatsCache::Book{};
  copyDocument(out.book.doc, sizeof(out.book.doc), server.document);
  out.book.firstDay = server.firstDay;
  out.book.lastDay = server.finishDay;
  out.book.finishDay = server.finishDay;
  out.book.seconds = server.seconds;
  out.book.newestWeek = NO_DAY;
  out.book.finished = server.finished;
  out.finished = server.finished;
  out.showTime = server.hasSeconds;
  out.showSessions = false;
}

void makeListRow(const MergedBook& book, const uint32_t index, const bool hasClockChip, rsf::ListRow& out) {
  rsf::makeListRow(book.book, index, hasClockChip, out);
  if (!book.showTime) detailWithoutTime(book.book, hasClockChip, out.detail, sizeof(out.detail));
}

void buildBookStats(const MergedBook& book, const bool hasClockChip, rsf::BookStatsRows& out) {
  rsf::buildBookStats(book.book, hasClockChip, out);
  // Row labels are the tr() pointers buildBookStats stores, so they compare by address.
  const char* readingTime = tr(STR_RS_READING_TIME);
  const char* sessions = tr(STR_RS_SESSIONS);
  const char* average = tr(STR_RS_AVG_SESSION);
  uint8_t kept = 0;
  for (uint8_t i = 0; i < out.count; i++) {
    const char* label = out.rows[i].label;
    const bool unknown =
        (!book.showTime && label == readingTime) || (!book.showSessions && (label == sessions || label == average));
    if (!unknown) out.rows[kept++] = out.rows[i];
  }
  out.count = kept;
}

}  // namespace StatsMerge
#endif
