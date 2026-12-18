#pragma once

#if CROSSMX_READING_STATS

#include <cstddef>
#include <cstdint>
#include <memory>

#include "StatsCache.h"
#include "StatsMath.h"
#include "sync/StatsParsers.h"
#include "sync/StatsPull.h"
#include "ui/FinishedBooksRows.h"

// Merges this device's stats cache with the server data cache (StatsPull) for Reading
// Rhythm, Finished Books and Book Stats. Those screens never use the network.
//
// The server figures already hold this device's uploads, but only up to the last Refresh.
// So a merged figure is never local + server: it is the larger of the two, per bucket,
// week or book, and day sets are joined. Each result is at most the true account figure
// and at least this device's own. The one addition is this device's undated time (sessions
// that started before 2000-01-01): the upload never sends it (ReadingSessionLog.cpp), so it
// is added to the server's per-book time.
//
// A screen merges only when every section it needs is cached; otherwise it shows the local
// data unchanged and its scope is this device. Rhythm needs the summary and the overview;
// Finished Books and Book Stats need the whole activity. The parser keeps MAX_ACTIVITY_BOOKS (32)
// books, so an account with more books on the server stays this device only on these two
// screens: a cut list would leave books out under "All Devices". Finished means the 100% rule on both sides: the local
// finish, or the server's progress percentage at 100%. The server's own finished counts
// (books_finished, finished_at alone) are never used.
namespace StatsMerge {

enum class Scope : uint8_t { THIS_DEVICE, ALL_DEVICES };

// tr() text of the scope line each screen shows.
const char* scopeText(Scope scope);

// ---- Reading Rhythm ----

// Merges the summary's time-of-day and weekday seconds and the overview's day history
// into days, which StatsCache::Summary::screenDays filled. local gives this device's
// reading days. today: StatsMath::today(), not NO_DAY. readingDays receives the merged
// count. Without both server sections, days stays as it was, readingDays is the local
// count, and the result is THIS_DEVICE.
Scope mergeRhythm(const StatsCache::Summary& local, int32_t today, const statsParsers::Summary* summary,
                  const statsParsers::Overview* overview, StatsMath::ScreenDays& days, uint32_t& readingDays);

// ---- Finished Books and Book Stats ----

// One server book, from the activity and the cached per-book activity.
struct ServerBook {
  char document[statsParsers::DOCUMENT_SIZE];
  int32_t firstDay;   // local day of started_at; NO_DAY when unknown
  int32_t finishDay;  // local day of finished_at when finished; NO_DAY otherwise
  uint32_t seconds;   // per-book activity total; 0 when not cached
  bool finished;      // progress reached 100%
  bool hasSeconds;    // a per-book activity record was read
  bool matched;       // a local book has this document
};

constexpr size_t MAX_SERVER_BOOKS = statsParsers::MAX_ACTIVITY_BOOKS + StatsPull::MAX_BOOKS;

// About 3.4 KB: allocate it.
struct ServerBooks {
  size_t count = 0;
  ServerBook books[MAX_SERVER_BOOKS];
};

// Adds the activity's books, then a per-book record (merged by document, either case).
// addActivity adds nothing and returns false when the activity list was cut.
bool addActivity(ServerBooks& out, const statsParsers::Activity& activity);
void addBookActivity(ServerBooks& out, const statsParsers::BookActivity& record);
// The entry for a document, in either case; nullptr when there is none.
ServerBook* find(ServerBooks& books, const char* document);

// Reads the cached activity and per-book records into out. False, with out empty, when
// the activity is not cached or was cut, or memory is short: the screen then stays
// THIS_DEVICE. Heap: the 3 KB Activity, then one 1.4 KB BookActivity, both freed on return.
bool loadServerBooks(ServerBooks& out);

// One document's entry, read the same way without a ServerBooks. Same false cases. found
// tells whether the server lists it; days receives its per-book record, or stays empty.
// Heap: the 3 KB Activity, freed before days (1.4 KB) is allocated.
bool loadServerBook(const char* document, ServerBook& out, bool& found,
                    std::unique_ptr<statsParsers::BookActivity>& days);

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

// Merges a local book with its server entry (nullptr: none) and, when given, its cached
// per-book days for the Minutes per Week chart.
void mergeBook(const StatsCache::Book& local, const ServerBook* server, const statsParsers::BookActivity* days,
               MergedBook& out);
// A finished book only the server knows: no title, sessions or pages.
void serverOnlyBook(const ServerBook& server, MergedBook& out);

// Finished Books rows of server-only books carry this bit in ListRow::bookIndex; the rest is
// their index in ServerBooks.
constexpr uint32_t SERVER_ROW = 0x80000000u;

// makeListRow for a merged book; without known time the detail leaves the time out.
void makeListRow(const MergedBook& book, uint32_t index, bool hasClockChip, readingstats::finished::ListRow& out);
// buildBookStats for a merged book, without the rows the merge cannot know.
void buildBookStats(const MergedBook& book, bool hasClockChip, readingstats::finished::BookStatsRows& out);

}  // namespace StatsMerge

#endif
