#if CROSSMX_READING_STATS
#include "StatsMerge.h"

#include <I18n.h>
#include <Logging.h>
#include <Memory.h>
#include <strings.h>

#include <algorithm>
#include <cstdio>
#include <string>

#include "sync/StatsDeviceId.h"

namespace StatsMerge {
namespace {

using StatsMath::NO_DAY;
namespace rsf = readingstats::finished;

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

// Fills an empty text; keeps one already there.
template <size_t N>
void fillText(char (&out)[N], const char* text) {
  if (out[0] == '\0') snprintf(out, N, "%s", text);
}

// The title and author the progress list gave, for what no device row has.
void fillTitle(ServerBook& entry, const statsParsers::BookTitle& found) {
  fillText(entry.title, found.title);
  fillText(entry.author, found.author);
}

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
  if (StatsMath::isFinished(book.percentageBp, book.finishedAt != 0)) {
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

void addRow(ServerBook& out, const statsParsers::DeviceBook& row) {
  out.sessions = addCapped(out.sessions, row.sessions);
  out.seconds = addCapped(out.seconds, row.seconds);
  out.pages = addCapped(out.pages, row.pages);
  if (row.pages > 0) out.pagedSeconds = addCapped(out.pagedSeconds, row.seconds);
  fillText(out.title, row.title);
  fillText(out.author, row.author);
  out.hasRows = true;
}

// Calls visit(row) for each row of every counted other device; stops with false when visit does.
// A counted device is one StatsSource::countedSlot accepts, once. False when the summary is
// missing, its device list is cut, or a counted device's rows are cut. With cut given, a cut stops nothing and sets it.
template <typename Visit>
bool forEachCountedRow(const OtherDevices& devices, Visit visit, bool* cut = nullptr) {
  const statsParsers::Summary* summary = devices.summary;
  if (summary == nullptr) return false;
  if (!StatsSource::wholeDeviceList(*summary, devices.devicesSkipped)) {
    if (cut == nullptr) return false;
    *cut = true;
  }
  static_assert(statsParsers::MAX_DEVICES <= 32, "claimed is a uint32 bitmask");
  uint32_t claimed = 0;  // bit N: summary->devices[N] was added
  for (size_t i = 0; i < devices.count && devices.read != nullptr && devices.scratch != nullptr; i++) {
    statsParsers::DeviceBooks& record = *devices.scratch;
    if (!devices.read(i, record)) continue;
    const int slot = StatsSource::countedSlot(*summary, record.deviceId, devices.ownId);
    if (slot < 0 || (claimed >> slot) & 1u) continue;
    claimed |= 1u << slot;
    if (record.cut) {
      if (cut == nullptr) return false;
      *cut = true;
    }
    for (size_t r = 0; r < record.count && r < statsParsers::MAX_DEVICE_BOOKS; r++) {
      if (!visit(record.books[r])) return false;
    }
  }
  return true;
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

bool addOtherDevices(ServerBooks& out, const OtherDevices& devices) {
  return forEachCountedRow(devices, [&out](const statsParsers::DeviceBook& row) {
    if (row.document[0] == '\0') return true;
    if (ServerBook* entry = find(out, row.document)) addRow(*entry, row);  // a book the activity lacks adds nothing
    return true;
  });
}

bool addOtherDevices(const OtherDevices& devices, ServerBook& out) {
  return forEachCountedRow(devices, [&out](const statsParsers::DeviceBook& row) {
    if (strcasecmp(row.document, out.document) == 0) addRow(out, row);
    return true;
  });
}

namespace {

// The cached summary and one device record, about 6.5 KB (Summary 0.75 KB + DeviceBooks 5.8 KB): one block, freed by
// the caller. A second DeviceBooks or a stack copy would not fit beside the Activity or the screen.
struct OtherBlock {
  statsParsers::Summary summary;
  statsParsers::DeviceBooks scratch;
};

// Loads the info and summary into block and describes the cached other devices in devices. ownId
// holds statsDeviceId::get() (12 characters: no heap with the small-string buffer).
bool loadOtherDevices(OtherBlock& block, std::string& ownId, OtherDevices& devices) {
  StatsPull::Info info;
  if (!StatsPull::loadInfo(info) || !StatsPull::loadSummary(block.summary)) return false;
  ownId = statsDeviceId::get();
  devices.summary = &block.summary;
  devices.devicesSkipped = info.devicesSkipped;
  devices.count = info.deviceBookCount;
  devices.read = [](const size_t index, statsParsers::DeviceBooks& record) {
    return StatsPull::readDeviceBooks(index, record);
  };
  devices.scratch = &block.scratch;
  devices.ownId = ownId.c_str();
  return true;
}

}  // namespace

bool loadServerBooks(ServerBooks& out) {
  out.count = 0;
  {
    auto activity = makeUniqueNoThrow<statsParsers::Activity>();
    if (!activity || !StatsPull::loadActivity(*activity) || !addActivity(out, *activity)) {
      out.count = 0;
      return false;
    }
  }
  auto block = makeUniqueNoThrow<OtherBlock>();
  std::string ownId;
  OtherDevices devices;
  if (!block || !loadOtherDevices(*block, ownId, devices) || !addOtherDevices(out, devices)) {
    out.count = 0;
    return false;
  }
  StatsPull::forEachBookTitle(
      [](const statsParsers::BookTitle& found, void* books) {
        if (ServerBook* entry = find(*static_cast<ServerBooks*>(books), found.document)) fillTitle(*entry, found);
      },
      &out);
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
  {
    // Run the gate even when not found, so the false cases match the list.
    auto block = makeUniqueNoThrow<OtherBlock>();
    std::string ownId;
    OtherDevices devices;
    if (!block || !loadOtherDevices(*block, ownId, devices)) return false;
    const bool whole = found ? addOtherDevices(devices, out)
                             : forEachCountedRow(devices, [](const statsParsers::DeviceBook&) { return true; });
    if (!whole) return false;
  }
  StatsPull::forEachBookTitle(
      [](const statsParsers::BookTitle& title, void* book) {
        auto& entry = *static_cast<ServerBook*>(book);
        if (strcasecmp(entry.document, title.document) == 0) fillTitle(entry, title);
      },
      &out);
  days = makeUniqueNoThrow<statsParsers::BookActivity>();
  if (!days || !StatsPull::findBookActivity(document, *days)) days.reset();  // the chart stays local
  return true;
}

bool loadReaderRows(const char* document, ServerBook& out, bool& cut) {
  cut = false;
  out = ServerBook{};
  copyDocument(out.document, sizeof(out.document), document);
  out.firstDay = NO_DAY;
  out.finishDay = NO_DAY;
  const auto block = makeUniqueNoThrow<OtherBlock>();
  std::string ownId;
  OtherDevices devices;
  if (!block || !loadOtherDevices(*block, ownId, devices)) return false;
  forEachCountedRow(
      devices,
      [&out](const statsParsers::DeviceBook& row) {
        if (strcasecmp(row.document, out.document) == 0) addRow(out, row);
        return true;
      },
      &cut);
  return out.hasRows;
}

bool othersLeftOut() {
  StatsPull::Info info;
  if (!StatsPull::loadInfo(info) || !info.hasSummary) return false;
  const auto summary = makeUniqueNoThrow<statsParsers::Summary>();
  if (!summary || !StatsPull::loadSummary(*summary)) return true;
  if (!StatsSource::wholeDeviceList(*summary, info.devicesSkipped)) return true;
  const std::string ownId = statsDeviceId::get();
  for (size_t i = 0; i < summary->deviceCount; i++) {
    if (StatsSource::countedSlot(*summary, summary->devices[i].id, ownId.c_str()) >= 0) return true;
  }
  return false;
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

bool forEachFinished(ServerBooks* server, const FinishedVisitor visit, void* context) {
  struct Walk {
    ServerBooks* server;
    FinishedVisitor visit;
    void* context;
    uint32_t index;
  } walk{server, visit, context, 0};
  const bool read = StatsCache::forEachBook(
      [](const StatsCache::Book& book, void* state) {
        auto& w = *static_cast<Walk*>(state);
        const uint32_t index = w.index++;
        ServerBook* entry = w.server != nullptr ? find(*w.server, book.doc) : nullptr;
        if (entry != nullptr) entry->matched = true;
        MergedBook merged;
        mergeBook(book, entry, nullptr, merged);
        if (merged.finished) w.visit(merged, index, w.context);
        return true;
      },
      &walk);
  if (!read) return false;
  for (size_t i = 0; server != nullptr && i < server->count; i++) {
    const ServerBook& entry = server->books[i];
    if (!entry.finished || entry.matched) continue;
    MergedBook merged;
    serverOnlyBook(entry, merged);
    visit(merged, SERVER_ROW | static_cast<uint32_t>(i), context);
  }
  return true;
}

readingstats::FinishedTotals countFinished(const int year) {
  struct Count {
    int year;
    readingstats::FinishedTotals totals;
  } count{year, {}};
  auto server = makeUniqueNoThrow<ServerBooks>();
  if (!server || !loadServerBooks(*server)) {
    server.reset();
    count.totals.othersLeftOut = othersLeftOut();
  }
  count.totals.known = forEachFinished(
      server.get(),
      [](const MergedBook& book, uint32_t, void* context) {
        auto& c = *static_cast<Count*>(context);
        ++c.totals.total;
        if (c.year > 0 && rsf::yearOfDay(book.book.finishDay) == c.year) ++c.totals.thisYear;
      },
      &count);
  if (count.totals.known) return count.totals;
  LOG_ERR("RSMERGE", "Stats cache books unreadable");
  return {};
}

void mergeBook(const StatsCache::Book& local, const ServerBook* server, const statsParsers::BookActivity* days,
               MergedBook& out) {
  out.book = local;
  out.finished = local.finished;
  out.showTime = true;
  out.showSessions = true;
  out.author[0] = '\0';
  if (server == nullptr) return;

  fillText(out.book.title, server->title);
  fillText(out.author, server->author);
  out.finished = local.finished || server->finished;
  out.book.finished = out.finished;
  // The server's finish day wins; the local one counts until the server has a date.
  if (server->finishDay != NO_DAY) out.book.finishDay = server->finishDay;
  out.book.firstDay = earlierDay(local.firstDay, server->firstDay);

  if (server->hasRows) {
    out.book.sessions = addCapped(out.book.sessions, server->sessions);
    out.book.seconds = addCapped(out.book.seconds, server->seconds);
    out.book.pages = addCapped(out.book.pages, server->pages);
    out.book.pagedSeconds = addCapped(out.book.pagedSeconds, server->pagedSeconds);
  }
  if (days != nullptr) mergeWeeks(out.book, *days);
}

void serverOnlyBook(const ServerBook& server, MergedBook& out) {
  out.book = StatsCache::Book{};
  copyDocument(out.book.doc, sizeof(out.book.doc), server.document);
  fillText(out.book.title, server.title);
  out.author[0] = '\0';
  fillText(out.author, server.author);
  out.book.firstDay = server.firstDay;
  out.book.lastDay = server.finishDay;
  out.book.finishDay = server.finishDay;
  out.book.sessions = server.sessions;
  out.book.seconds = server.seconds;
  out.book.pages = server.pages;
  out.book.pagedSeconds = server.pagedSeconds;
  out.book.newestWeek = NO_DAY;
  out.book.finished = server.finished;
  out.finished = server.finished;
  out.showTime = server.hasRows;
  out.showSessions = server.hasRows;
}

void makeListRow(const MergedBook& book, const uint32_t index, const bool datesKnown, rsf::ListRow& out) {
  rsf::makeListRow(book.book, index, datesKnown, out, book.showTime);
}

void buildBookStats(const MergedBook& book, const bool datesKnown, rsf::BookStatsRows& out) {
  rsf::buildBookStats(book.book, datesKnown, out);
  // Row labels are the tr() pointers buildBookStats stores, so they compare by address.
  const char* readingTime = tr(STR_RS_READING_TIME);
  const char* sessions = tr(STR_RS_SESSIONS);
  const char* average = tr(STR_RS_AVG_SESSION);
  for (uint8_t i = 0; i < out.count; i++) {
    rsf::StatRow& row = out.rows[i];
    const bool unknown = (!book.showTime && row.label == readingTime) ||
                         (!book.showSessions && (row.label == sessions || row.label == average));
    if (unknown) snprintf(row.value, sizeof(row.value), "--");
  }
}

}  // namespace StatsMerge
#endif
