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
// counts a session twice. Sums: sessions, seconds and pages. Rows count only for a book the
// activity lists, so both screens see the same books; a row under another hash (a merged copy)
// adds nothing.
//
// The Book Stats chart, per day or per week, takes for each bar the larger of the local seconds and the
// account's cached per-book days (BOOK_ACTIVITY, which hold this device's uploads too). It is at
// least this device's figure and at most the account's; the rows' days (DEVICE_DAYS) are not read here.
//
// A screen merges only when everything it needs is cached; otherwise it shows the local data
// unchanged, with a note when othersLeftOut(). It needs the whole activity (the parser keeps
// MAX_ACTIVITY_BOOKS (32) books, so an account with more books on the server shows local
// data only on these two screens), the summary with a whole device list (StatsSource::wholeDeviceList)
// and every counted device's rows uncut: a cut list would leave out books or time.
// A listed device without rows adds nothing, as in StatsSource. Finished means
// StatsMath::isFinished on either side: the local finish, or the activity's progress or finished_at.
// The server's finish date wins over the local one. The server's own finished counts
// (books_finished, completed) are never used. The local title wins; the rows' title serves
// a book without one, then the title ProgressTitles found in the server's progress list.
namespace StatsMerge {

// ---- Finished Books and Book Stats ----

// One server book: its activity entry and the other devices' rows for its document.
struct ServerBook {
  char document[statsParsers::DOCUMENT_SIZE];
  int32_t firstDay;                             // local day of started_at; NO_DAY when unknown
  int32_t finishDay;                            // local day of finished_at when finished; NO_DAY otherwise
  char title[statsParsers::BOOK_TITLE_SIZE];    // of the first row that has one, else the progress list's
  char author[statsParsers::BOOK_AUTHOR_SIZE];  // the same
  uint32_t sessions;                            // other devices' rows, summed
  uint32_t seconds;
  uint32_t pages;
  uint32_t pagedSeconds;  // seconds of the rows that have pages
  bool finished;          // StatsMath::isFinished for the activity's book
  bool hasRows;           // at least one other device has a row for it
  bool matched;           // a local book has this document
};

constexpr size_t MAX_SERVER_BOOKS = statsParsers::MAX_ACTIVITY_BOOKS;

// About 6.5 KB: allocate it.
struct ServerBooks {
  size_t count = 0;
  ServerBook books[MAX_SERVER_BOOKS];
};

// Reads the index-th cached DEVICE_BOOKS record (StatsPull::readDeviceBooks); false when it cannot
// be read. Captureless, so the pure functions below need no SD card.
using DeviceBooksReader = bool (*)(size_t index, statsParsers::DeviceBooks& out);

// The cached other devices, as StatsSource::Server gives them.
struct OtherDevices {
  const statsParsers::Summary* summary = nullptr;  // nullptr: not cached
  uint8_t devicesSkipped = 0;                      // StatsPull::Info::devicesSkipped
  size_t count = 0;                                // DEVICE_BOOKS records (Info::deviceBookCount)
  DeviceBooksReader read = nullptr;
  statsParsers::DeviceBooks* scratch = nullptr;  // receives each record in turn
  const char* ownId = "";                        // statsDeviceId::get(); compared in either case
};

// Adds the activity's books. Adds nothing and returns false when the activity list was cut.
bool addActivity(ServerBooks& out, const statsParsers::Activity& activity);
// Adds every counted device's rows to the entry of their document (either case); rows of a book out
// does not hold are skipped. Call it after addActivity. False when the summary is missing or its
// device list is cut, or a counted device's rows are cut: the screen then shows local data only.
bool addOtherDevices(ServerBooks& out, const OtherDevices& devices);
// The same for one book's entry: adds the rows whose document matches out.document. The same
// false cases.
bool addOtherDevices(const OtherDevices& devices, ServerBook& out);
// The entry for a document, in either case; nullptr when there is none.
ServerBook* find(ServerBooks& books, const char* document);

// Reads the cached activity and other devices into out. False, with out empty, in the cases
// above, when nothing is cached, or when memory is short: the screen then shows local data only.
// Heap: the 3 KB Activity, freed; then the 0.75 KB Summary and one 5.8 KB DeviceBooks, freed on
// return.
bool loadServerBooks(ServerBooks& out);

// One document's entry, read the same way without a ServerBooks. Same false cases. found tells
// whether the activity lists it (rows count only then). days receives its cached per-book days
// for the chart, or stays empty. Heap: the 3 KB Activity, freed; the 6.5 KB Summary and
// DeviceBooks block, freed; then days (1.4 KB).
bool loadServerBook(const char* document, ServerBook& out, bool& found,
                    std::unique_ptr<statsParsers::BookActivity>& days);

// One document's rows of the other devices alone, for a book the activity does not list or while a list
// is cut: no date or finish is known. cut: a list was cut, so the sum can miss a device. False without a row for it.
// Heap: the 6.5 KB Summary and DeviceBooks block, freed.
bool loadReaderRows(const char* document, ServerBook& out, bool& cut);

// After a failed loadServerBooks or loadServerBook: true when the cache knows another reader, whose reading the local
// figures miss. The screen then shows STR_RS_CUT_READERS. False before the first sync and with no other
// reader; the shared session id does not count as one, because old sessions of this reader can be under it. Heap:
// the 0.75 KB Summary, freed; true when that does not fit.
bool othersLeftOut();

// Finished Books' first pass: marks the server entry of a local book as matched and returns
// whether the merged book is finished (the same rule as mergeBook).
bool claimLocal(ServerBooks& server, const StatsCache::Book& local);
// Finished books no claimLocal call matched.
size_t serverOnlyFinished(const ServerBooks& server);

// A book as a merged screen shows it, in StatsCache::Book form so FinishedBooksRows
// formats it.
struct MergedBook {
  StatsCache::Book book;
  char author[statsParsers::BOOK_AUTHOR_SIZE];  // the server's; empty when unknown
  bool finished;                                // finished locally or on the server
  bool showTime;                                // book.seconds is known; false for a book only the server knows
  bool showSessions;                            // sessions and average count every second of book.seconds
};

// Merges a local book with its server entry (nullptr: none): the activity's finish and dates, and
// the other devices' rows added to the local sessions, time and pages. The server's title only fills
// an empty local one. days, when given, are the cached per-book days, merged into the weekly chart by
// the larger value per week; Book Stats uses them per day for a short book.
void mergeBook(const StatsCache::Book& local, const ServerBook* server, const statsParsers::BookActivity* days,
               MergedBook& out);
// A book only other readers read, finished when the activity says so: no chart; title, author, time, sessions and pages
// from the other devices' rows, unknown without them.
void serverOnlyBook(const ServerBook& server, MergedBook& out);

// Finished Books rows of server-only books carry this bit in ListRow::bookIndex; the rest is
// their index in ServerBooks.
constexpr uint32_t SERVER_ROW = 0x80000000u;

// Calls visit for every finished book of the merge: the local ones in file order with their
// StatsCache::readBook index, then those only the server knows with SERVER_ROW | their index.
// server: nullptr for this device only; its matched marks are set. False when the book cache cannot be read.
using FinishedVisitor = void (*)(const MergedBook& book, uint32_t index, void* context);
bool forEachFinished(ServerBooks* server, FinishedVisitor visit, void* context);

// How many books forEachFinished visits, with the cached server books when they load: the count of the
// hub and the Statistics sleep page, and the length of the Finished Books list. year: calendar year of
// today for thisYear, 0 when unknown. known is false when the book cache cannot be read. Heap:
// ServerBooks (about 6.5 KB) and what loadServerBooks needs, freed on return; without it the count is
// this device's alone, and othersLeftOut tells whether that misses another reader.
readingstats::FinishedTotals countFinished(int year);

// makeListRow for a merged book; without known time the detail leaves the time out.
void makeListRow(const MergedBook& book, uint32_t index, bool datesKnown, readingstats::finished::ListRow& out);
// buildBookStats for a merged book; a value the merge cannot know reads "--".
void buildBookStats(const MergedBook& book, bool datesKnown, readingstats::finished::BookStatsRows& out);

}  // namespace StatsMerge

#endif
