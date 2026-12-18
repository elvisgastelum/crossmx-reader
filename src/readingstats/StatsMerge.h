#pragma once

#if CROSSMX_READING_STATS

#include <cstddef>
#include <cstdint>
#include <memory>

#include "StatsCache.h"
#include "StatsMath.h"
#include "StatsSource.h"
#include "sync/StatsParsers.h"
#include "sync/StatsPull.h"
#include "ui/FinishedBooksRows.h"

// Merges this device's stats cache with the server data cache (StatsPull) for Finished Books
// and Book Stats. Those screens never use the network. Book figures follow the StatsSource rule:
// this device's local figures plus each other device's cached book rows (DEVICE_BOOKS), once.
// This device's server rows are never read: StatsPull never fetches them, and StatsSource's
// countedSlot also skips the shared session id, unlisted devices and a second record of a device.
// The local session log is always at least as new as this device's upload, so the sum never
// counts a session twice. Sums: sessions, seconds, pages and the Minutes per Week chart.
//
// A screen merges only when everything it needs is cached; otherwise it shows the local data
// unchanged and its scope is this device. It needs the whole activity (the parser keeps
// MAX_ACTIVITY_BOOKS (32) books, so an account with more books on the server stays this device
// only on these two screens), the summary with a whole device list (StatsSource::wholeDeviceList)
// and every counted device's rows uncut: a cut list would leave books or time out under "All
// Devices". A listed device without rows adds nothing, as in StatsSource. Finished means the 100%
// rule on both sides: the local finish, or the activity's progress percentage at 100%. The
// server's own finished counts (books_finished, finished_at alone, completed) are never used.
namespace StatsMerge {

using Scope = StatsSource::Scope;
using StatsSource::scopeText;

// ---- Finished Books and Book Stats ----

// One server book: its activity entry and the other devices' rows for its document.
struct ServerBook {
  char document[statsParsers::DOCUMENT_SIZE];
  int32_t firstDay;   // local day of started_at; NO_DAY when unknown
  int32_t finishDay;  // local day of finished_at when finished; NO_DAY otherwise
  uint32_t sessions;  // other devices' rows, summed
  uint32_t seconds;
  uint32_t pages;
  bool finished;  // the activity's progress reached 100%
  bool hasRows;   // at least one other device has a row for it
  bool matched;   // a local book has this document
};

// The activity's books, plus up to 8 books only other devices' rows name. More rows' books than
// that keep the screens this device only.
constexpr size_t MAX_SERVER_BOOKS = statsParsers::MAX_ACTIVITY_BOOKS + 8;

// About 3.8 KB: allocate it.
struct ServerBooks {
  size_t count = 0;
  ServerBook books[MAX_SERVER_BOOKS];
};

// Other devices' Minutes per Week of one book, summed: the same weeks as StatsCache::Book.
struct OtherWeeks {
  int32_t newestWeek = StatsMath::NO_DAY;  // Monday of weekSeconds[BOOK_WEEKS - 1]
  uint32_t weekSeconds[StatsCache::BOOK_WEEKS] = {};
};

// Reads the index-th cached DEVICE_BOOKS record (StatsPull::readDeviceBooks); false when it cannot
// be read. Captureless, so the pure functions below need no SD card.
using DeviceBooksReader = bool (*)(size_t index, statsParsers::DeviceBooks& out);

// The cached other devices, as StatsSource::Server gives them.
struct OtherDevices {
  const statsParsers::Summary* summary = nullptr;  // nullptr: not cached
  uint8_t devicesSkipped = 0;                      // StatsPull::Info::devicesSkipped
  size_t count = 0;                                // records read can read
  DeviceBooksReader read = nullptr;
  statsParsers::DeviceBooks* scratch = nullptr;  // receives each record in turn
  const char* ownId = "";                        // statsDeviceId::get(); compared in either case
};

// Adds the activity's books. Adds nothing and returns false when the activity list was cut.
bool addActivity(ServerBooks& out, const statsParsers::Activity& activity);
// Adds every counted device's rows to out by document (either case), with an entry for a book the
// activity lacks. False when the summary is missing or its device list is cut, a counted device's
// rows are cut, or out has no room for a book: the screen then stays THIS_DEVICE.
bool addOtherDevices(ServerBooks& out, const OtherDevices& devices);
// The same for one document: adds its rows to out and their weeks to weeks; found is set when a
// counted row has it. The same false cases, but room.
bool addOtherDevices(const char* document, const OtherDevices& devices, ServerBook& out, OtherWeeks& weeks,
                     bool& found);
// The entry for a document, in either case; nullptr when there is none.
ServerBook* find(ServerBooks& books, const char* document);

// Reads the cached activity and other devices into out. False, with out empty, in the cases
// above, when nothing is cached, or when memory is short: the screen then stays THIS_DEVICE.
// Heap: the 3 KB Activity, freed; then the 0.75 KB Summary and one 3.7 KB DeviceBooks, freed on
// return.
bool loadServerBooks(ServerBooks& out);

// One document's entry and weeks, read the same way without a ServerBooks. Same false cases.
// found tells whether the activity or a counted row has it. Heap as loadServerBooks.
bool loadServerBook(const char* document, ServerBook& out, bool& found, OtherWeeks& weeks);

// Finished Books' first pass: marks the server entry of a local book as matched and returns
// whether the merged book is finished (the same rule as mergeBook).
bool claimLocal(ServerBooks& server, const StatsCache::Book& local);
// Finished books no claimLocal call matched.
size_t serverOnlyFinished(const ServerBooks& server);

// A book as a merged screen shows it, in StatsCache::Book form so FinishedBooksRows
// formats it.
struct MergedBook {
  StatsCache::Book book;
  bool finished;      // local or server 100% rule
  bool showTime;      // book.seconds is known; false for a book only the server knows
  bool showSessions;  // sessions and average count every second of book.seconds
};

// Merges a local book with its server entry (nullptr: none): the activity's finish and dates, and
// the other devices' rows added to the local sessions, time and pages. weeks, when given, is added
// to the Minutes per Week chart.
void mergeBook(const StatsCache::Book& local, const ServerBook* server, const OtherWeeks* weeks, MergedBook& out);
// A finished book only the server knows: no title; time, sessions and pages from the other
// devices' rows, unknown without them. weeks as in mergeBook.
void serverOnlyBook(const ServerBook& server, const OtherWeeks* weeks, MergedBook& out);

// Finished Books rows of server-only books carry this bit in ListRow::bookIndex; the rest is
// their index in ServerBooks.
constexpr uint32_t SERVER_ROW = 0x80000000u;

// makeListRow for a merged book; without known time the detail leaves the time out.
void makeListRow(const MergedBook& book, uint32_t index, bool hasClockChip, readingstats::finished::ListRow& out);
// buildBookStats for a merged book, without the rows the merge cannot know.
void buildBookStats(const MergedBook& book, bool hasClockChip, readingstats::finished::BookStatsRows& out);

}  // namespace StatsMerge

#endif
