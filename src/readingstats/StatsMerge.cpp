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
