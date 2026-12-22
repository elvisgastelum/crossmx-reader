#pragma once

#if CROSSMX_READING_STATS

#include <cstddef>
#include <cstdint>

#include "SessionLogReader.h"
#include "StatsMath.h"

// Derived reading-stats cache, so screens and uploads do not read the whole
// session log. Built only from /.crosspoint/reading_sessions.jsonl and the page
// sidecar; deleting it loses nothing, the next update() rebuilds it.
//
// File /.crosspoint/reading_stats.bin, written as reading_stats.tmp and then moved
// over the old file (Storage.replaceFile). Layout, little-endian:
//   Header, HEADER_SIZE (124) bytes:
//     0 u8 VERSION, 1..3 zero
//     4 u32 log offset consumed (end of the last complete line read)
//     8 u32 log size at that read
//    12 u32 sessions        16 u64 seconds        24 u32 longest session seconds
//    28 u32 pages           32 u64 paged seconds  40 u32 undated sessions
//    44 u32 books finished  48 u32 reading days   52 i32 first day
//    56 i32 newest day, 60 u32 run of kept days ending at it, 64 u32 longest run
//       (a line dated late, older than the newest day, counts again from the kept days)
//    68 u32 tod[4]          84 u32 dow[7]
//   112 u32 book count     116 u16 day count     118 u16 zero
//   120 u32 timezone rule: tzRule() when the cache was built
//   Day records, day count x 6 bytes, days ascending: u16 day, u32 seconds.
//     The newest MAX_DAYS reading days. Every session dated 2000-01-01 to
//     2099-12-31 (StatsMath::localDay) counts, on every board: the cache never
//     looks at the clock.
//   Book records, book count x BOOK_RECORD_SIZE (180) bytes, in order of the
//   book's first session in the log:
//     0 doc[16] (binary)  16 title[80] (UTF-8, NUL padded)
//    96 i32 first day   100 i32 last day   104 i32 finish day
//   108 u32 sessions    112 u32 seconds    116 u32 pages    120 u32 paged seconds
//   124 u32 tod[4]      140 i32 newest week (its Monday)   144 u32 week seconds[8]
//   176 u16 last progress (bp)   178 u8 flags (bit 0 finished)   179 u8 zero
// Days are StatsMath::localDay() numbers; NO_DAY (-1) means none.
//
// Rebuild rule: update() starts again from log offset 0 when the file is missing,
// has another version byte or an inconsistent size, when the log is now
// smaller than the stored log size (the log was replaced), or when the timezone
// rule differs from the stored one. Older firmware sees another version byte and
// rebuilds its own layout; neither ever reads the held sessions file. Otherwise it reads only
// the log bytes after the stored offset. Bump VERSION whenever the layout changes
// or a StatsMath rule stored here changes (localDay, localHour, timeOfDay,
// weekday, sessionFinishes).
//
// update() and the readers below open the file on each call: run them on one
// task, or a reader may see a newer file than the Summary it loaded.
namespace StatsCache {

constexpr char PATH[] = "/.crosspoint/reading_stats.bin";
constexpr char TEMP_PATH[] = "/.crosspoint/reading_stats.tmp";
constexpr uint8_t VERSION = 3;
constexpr size_t HEADER_SIZE = 124;
constexpr size_t DAY_RECORD_SIZE = 6;
constexpr size_t BOOK_RECORD_SIZE = 180;
// Enough for the 730-day history bitmap, the 12-week calendar and the 7-day chart.
constexpr size_t MAX_DAYS = StatsMath::HISTORY_DAYS;
constexpr size_t BOOK_WEEKS = 8;
// Books changed by one write. More distinct books in the new log lines mean more
// writes of the whole file, never more RAM.
constexpr size_t PENDING_BOOKS = 16;

struct Book {
  char doc[SessionLogReader::DOC_ID_LENGTH + 1];      // lowercase hex
  char title[SessionLogReader::MAX_TITLE_BYTES + 1];  // newest non-empty title in the log
  int32_t firstDay;                                   // first dated session; NO_DAY when none is dated
  int32_t lastDay;                                    // newest dated session
  int32_t finishDay;  // day of the finishing session; NO_DAY when undated or not finished
  uint32_t sessions;
  uint32_t seconds;
  uint32_t pages;                              // forward pages of sessions with a sidecar record
  uint32_t pagedSeconds;                       // seconds of those sessions
  uint32_t tod[StatsMath::TIME_OF_DAY_COUNT];  // seconds, dated sessions only
  int32_t newestWeek;                          // Monday of weekSeconds[BOOK_WEEKS - 1]; NO_DAY when none
  uint32_t weekSeconds[BOOK_WEEKS];            // Monday-first weeks, oldest first
  uint16_t lastToBp;                           // progress at the end of the newest session
  bool finished;                               // a session passed StatsMath::sessionFinishes()
};

// Header and day records of the cache, about 4.5 KB: allocate it, not on a task
// stack. Fields are the file layout above.
struct Summary {
  uint32_t logOffset = 0;
  uint32_t logSize = 0;
  uint32_t sessions = 0;
  uint64_t seconds = 0;
  uint32_t longestSessionSeconds = 0;
  uint32_t pages = 0;
  uint64_t pagedSeconds = 0;
  uint32_t undatedSessions = 0;
  uint32_t booksFinished = 0;
  // Distinct dated days. A day first seen when MAX_DAYS newer days are kept is not counted.
  uint32_t readingDays = 0;
  int32_t firstDay = StatsMath::NO_DAY;
  int32_t lastDay = StatsMath::NO_DAY;
  uint32_t run = 0;
  uint32_t longestRun = 0;
  uint32_t tod[StatsMath::TIME_OF_DAY_COUNT] = {};
  uint32_t dow[7] = {};
  uint32_t bookCount = 0;
  uint16_t dayCount = 0;
  uint16_t days[MAX_DAYS] = {};
  uint32_t daySeconds[MAX_DAYS] = {};
  uint32_t tzRule = 0;  // tzRule() the cache was built under

  // Same meaning as StatsMath::Accumulator::totals(), screenDays() and snapshot()
  // over the whole log, with hasClockChip and today passed the same way.
  // Two differences, because the cache never knows today: a day after today still
  // counts in readingDays and in longestRun. readingDays counts distinct days, not
  // the Accumulator's estimate.
  StatsMath::Totals totals() const;
  bool screenDays(bool hasClockChip, int32_t today, StatsMath::ScreenDays& out) const;
  void snapshot(int32_t today, StatsMath::Snapshot& out) const;
};

enum class UpdateResult : uint8_t { UNCHANGED, UPDATED, REBUILT, FAILED };

// Reads the new log lines and rewrites the cache when they changed it.
// Heap: one block of about 8.6 KB (Summary, PENDING_BOOKS book changes, scratch
// records and the page sidecar cursor) plus SessionLogReader's 513-byte line,
// freed on return. A rebuild also keeps the sidecar file open until it returns.
// On FAILED the file holds the last complete write: the old cache, or an earlier
// batch of this update with its own offset. Blocks for the SD reads and writes.
// A rebuild reads the whole log once and the page sidecar about twice, through
// PageSidecar::Cursor, unless the clock went back more than Cursor::MAX_RUNS
// times (see PageSidecar::Cursor). An update calls PageSidecar::find once per
// new session.
// Must not run while a reader can flush a session: the cursor does not see
// sidecar records appended after a rebuild starts.
UpdateResult update();

// FNV-1a hash of the TZ environment rule the process runs under (HalClock::setTimezone).
uint32_t tzRule();

// Reads the header and day records. False when the file is missing or invalid.
bool load(Summary& out);

// Adds one session that is not in the log (a held session, see localStats) to a loaded Summary in RAM,
// by the same rules as a log line. start 0 counts it as undated. Never write such a Summary back:
// update() loads its own.
void addOverlay(Summary& summary, int64_t start, uint32_t seconds, int16_t utcOffsetMinutes, bool pagesKnown,
                uint16_t pages);
// Book record at index (0 .. bookCount - 1).
bool readBook(size_t index, Book& out);
// Book whose doc id matches, in either hex case.
bool findBook(const char* doc, Book& out);
// Calls visit for every book in file order until it returns false. False when
// the file cannot be read.
bool forEachBook(bool (*visit)(const Book& book, void* context), void* context);

}  // namespace StatsCache

#endif
