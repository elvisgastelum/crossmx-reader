#pragma once

#if CROSSMX_READING_STATS

#include <cstddef>
#include <cstdint>

#include "StatsSyncClient.h"
#include "readingstats/StatsMath.h"

// Bounded readers for the stats GETs (crosspoint-sync docs/API.md): the account-wide ones, one
// other device's snapshot and its per-book rows. Each fetch sends one GET through
// StatsSyncClient::get with its own filter, nesting limit and body cap, then copies the kept
// fields into a fixed-size struct the caller owns. The parsed JSON lives on the heap only inside
// the call and takes about the endpoint's *_MAX_HEAP at most (plus a small header per block):
// past it the parse fails. Activity is about 3 KB and BookActivity about 1.4 KB, too big for a
// small task stack; DeviceStats is about 0.5 KB, DeviceBooks about 5.8 KB and DeviceDays 1 KB.
//
// Outcomes are the client's. A 200 whose body lacks a required field, or has it with the wrong
// type, returns TRANSIENT like any other unusable answer: the caller keeps its data and retries.
// On any outcome but OK the struct is cleared.
//
// Lists keep their first entries in response order; the *Total fields count every valid entry, so
// a caller can tell when a list was cut.
//
// /stats/activity sends every book and the account's whole day history, and the server cannot
// limit either. The filter keeps every book, at about 200 bytes of heap each on the device, so
// ACTIVITY_MAX_HEAP trips first, at roughly 80 books. Past that, or past ACTIVITY_MAX_BODY, every
// fetchActivity returns TRANSIENT; per-book activity and the overview keep working.
//
// GET /api/v1/stats/sessions/export is never fetched: it has no size bound.
namespace statsParsers {

// Body caps, all below SyncRequest::BUFFER_SIZE: a body of 32 KiB or more is never parsed.
constexpr size_t SUMMARY_MAX_BODY = 8 * 1024;
constexpr size_t OVERVIEW_MAX_BODY = 4 * 1024;
constexpr size_t ACTIVITY_MAX_BODY = 32 * 1024 - 1;
constexpr size_t BOOK_ACTIVITY_MAX_BODY = 32 * 1024 - 1;
constexpr size_t DEVICE_STATS_MAX_BODY = 32 * 1024 - 1;
constexpr size_t DEVICE_BOOKS_MAX_BODY = 32 * 1024 - 1;
// Heap for one parsed answer: ArduinoJson pools and copied strings. TLS stays open while it parses,
// and SyncRequest::ready() asks for only 40 KB free before the handshake.
constexpr size_t SUMMARY_MAX_HEAP = 8 * 1024;
constexpr size_t OVERVIEW_MAX_HEAP = 8 * 1024;
constexpr size_t ACTIVITY_MAX_HEAP = 16 * 1024;
constexpr size_t BOOK_ACTIVITY_MAX_HEAP = 16 * 1024;
constexpr size_t DEVICE_STATS_MAX_HEAP = 16 * 1024;
// 1 KB under the others: the DeviceDays block (under 1 KB) is held beside this parse, so the two together
// take no more than the 16 KB the parse had alone.
constexpr size_t DEVICE_BOOKS_MAX_HEAP = 15 * 1024;

// Server ids and names are cut to these sizes; names at a UTF-8 character boundary.
constexpr size_t DEVICE_ID_SIZE = 33;
constexpr size_t DEVICE_NAME_SIZE = 32;
// docs/API.md "Document identity": up to 64 chars of [A-Za-z0-9._-].
constexpr size_t DOCUMENT_SIZE = 65;
// Title and author bytes kept per book row, with the terminator: 107 bytes a row, 3.3 KB in a full
// DeviceBooks. A longer text is cut at a UTF-8 character boundary and ends with "…".
constexpr size_t BOOK_TITLE_SIZE = 64;
constexpr size_t BOOK_AUTHOR_SIZE = 43;
constexpr size_t MAX_DEVICES = 8;
constexpr size_t MAX_ACTIVITY_BOOKS = 32;
constexpr size_t MAX_BOOK_DAYS = 64;
// days for /stats/overview is clamped to 1..MAX_OVERVIEW_DAYS (the server's default), so its
// bitmap fits OVERVIEW_HISTORY_BYTES.
constexpr uint16_t MAX_OVERVIEW_DAYS = 365;
constexpr size_t OVERVIEW_HISTORY_BYTES = (MAX_OVERVIEW_DAYS + 7) / 8;
// Per-day seconds kept for each other device: 12 weeks, one heat map.
constexpr size_t DEVICE_DAYS = 84;
// Book rows kept for each other device. An account with more books than the activity keeps is
// this device only on Finished Books and Book Stats anyway.
constexpr size_t MAX_DEVICE_BOOKS = MAX_ACTIVITY_BOOKS;
// Per-day book seconds kept for each other device, over all its books (DeviceDays). One book has at most
// one entry a day, so its own cap is the whole window: DEVICE_DAYS, and one day more because a device in
// an earlier time zone may already be on tomorrow. 32 books of 84 days would take 10.5 KB a device;
// 240 entries hold a full window at almost 3 books a day. Past that the oldest day goes first.
constexpr size_t MAX_DEVICE_BOOK_DAYS = DEVICE_DAYS + 1;
constexpr size_t MAX_DEVICE_DAYS = 240;
// Items asked per page of /stats/books. Each item sends the book's whole daily list (about 36 bytes
// a day; since= does not trim it), which the filter drops: fetchDeviceBooks reads it from the body
// text, without heap. A page fits DEVICE_BOOKS_MAX_BODY while
// its books average up to about 100 reading days on that device; past that the page is TRANSIENT
// and the device's old rows stay. Fewer items a page would mean more GETs on every Refresh.
// The kept fields take a few hundred bytes of heap per item, plus the whole title and author before
// they are cut: up to 512 characters each on the server. A page whose texts average about 1.6 KB an
// item, possible only in non-ASCII scripts, passes DEVICE_BOOKS_MAX_HEAP and is TRANSIENT too.
constexpr uint8_t DEVICE_BOOKS_PAGE = 8;
// The opaque next cursor of /stats/books ("<document>:<device id>" today), with its terminator.
// A longer one cannot be sent back: the fetch returns TRANSIENT.
constexpr size_t CURSOR_SIZE = 129;

struct Device {
  char id[DEVICE_ID_SIZE];
  char name[DEVICE_NAME_SIZE];  // empty when the server knows none
  uint32_t updatedAt;           // Unix seconds; 0 when absent
};

// GET /api/v1/stats/summary. Required: sessions, seconds.
struct Summary {
  uint32_t sessions;
  uint32_t seconds;
  uint32_t pages;
  // Books the server counts as completed. Never shown in place of StatsMath::isFinished.
  uint32_t serverCompleted;
  uint32_t tod[StatsMath::TIME_OF_DAY_COUNT];  // seconds, StatsMath::TimeOfDay order
  uint32_t dow[7];
  int32_t anchorDay;  // days since 2000-01-01; StatsMath::NO_DAY when absent
  bool hasHistory;    // history holds a decoded history_b64: bit N is anchorDay - N
  uint8_t history[StatsMath::HISTORY_BYTES];
  uint32_t streak;
  uint32_t currentStreak;
  uint8_t deviceCount;
  uint16_t devicesTotal;
  Device devices[MAX_DEVICES];
};

// GET /api/v1/stats/overview?tz=&days=. Required: anchor_day, reading_days.
struct Overview {
  int32_t anchorDay;
  uint16_t days;
  uint16_t historyBytes;  // bytes of history decoded; bit N is anchorDay - N
  uint8_t history[OVERVIEW_HISTORY_BYTES];
  uint32_t readingDays;
  uint32_t currentStreak;
  uint32_t longestStreak;
  // The server's finished counts. Parsed for completeness; never shown: the screens
  // count books with StatsMath::isFinished.
  uint32_t serverBooksFinished;
  uint32_t serverFinishedThisYear;
  uint32_t pagesRead;
  uint32_t pageCountsPending;
  uint32_t seconds;
  uint32_t sessions;
  uint32_t todaySeconds;
  uint32_t weekSeconds;
};

struct ActivityBook {
  char document[DOCUMENT_SIZE];
  uint32_t startedAt;  // Unix seconds; 0 when absent
  uint32_t lastAt;
  uint32_t finishedAt;  // 0 when not finished
  uint32_t pageCount;
  uint32_t pagesRead;
  int32_t daysToFinish;   // -1 when null
  uint16_t percentageBp;  // 0..StatsMath::PROGRESS_FULL_BP
};

// GET /api/v1/stats/activity?tz=. Required: books (an array). The per-day "days" list is not read.
struct Activity {
  uint32_t pagesTotal;
  uint32_t pageCountsPending;
  uint16_t bookCount;
  uint16_t booksTotal;
  ActivityBook books[MAX_ACTIVITY_BOOKS];
};

struct BookDay {
  int32_t day;  // days since 2000-01-01
  uint32_t syncs;
  uint32_t pages;
  uint32_t seconds;
  uint16_t fromBp;
  uint16_t toBp;
};

// GET /api/v1/stats/books/{document}/activity?tz=. Required: document. Days with a malformed
// "day" are skipped.
struct BookActivity {
  ActivityBook book;  // document is the server's canonical hash
  bool completed;
  bool startManual;
  bool finishManual;
  uint32_t totalSeconds;  // over every valid day, kept or not
  uint16_t dayCount;
  uint16_t daysTotal;
  BookDay days[MAX_BOOK_DAYS];
};

// One device's raw snapshot from GET /api/v1/stats/global?device_id=&since=. Required: a devices[]
// entry whose device_id matches the one asked for, with a stats object holding sessions and
// seconds. Days with a malformed "date" are skipped.
struct DeviceStats {
  Device device;  // id, name and updated_at of the matching entry
  uint32_t sessions;
  uint32_t seconds;
  uint32_t pages;
  uint32_t serverCompleted;  // the device's completed count; never shown in place of the local rule
  uint32_t tod[StatsMath::TIME_OF_DAY_COUNT];
  uint32_t dow[7];
  // The newest valid day of stats.daily (days since 2000-01-01, the device's local dates);
  // StatsMath::NO_DAY when it has none. daySeconds[N] is day lastDay - N; older days are dropped.
  int32_t lastDay;
  uint32_t daySeconds[DEVICE_DAYS];
};

// One other device's row of a book, from GET /api/v1/stats/books?device_id=.
struct DeviceBook {
  char document[DOCUMENT_SIZE];  // the hash the device uploaded the row with
  char title[BOOK_TITLE_SIZE];   // the server's metadata; empty when it has none
  char author[BOOK_AUTHOR_SIZE];
  uint32_t sessions;
  uint32_t seconds;
  uint32_t pages;
};

// Every book row of one other device, filled page by page. About 5.8 KB: allocate it.
struct DeviceBooks {
  char deviceId[DEVICE_ID_SIZE];
  uint8_t count;  // rows kept, in the server's order (by document)
  // The device has more rows than MAX_DEVICE_BOOKS, or more pages than a refresh asks for.
  // Its figures are then not whole: a screen that needs them stays this device only.
  bool cut;
  DeviceBook books[MAX_DEVICE_BOOKS];
};

// One other device's reading of one book on one day.
struct DeviceDay {
  uint8_t book;      // index in DeviceBooks::books of the same device
  uint8_t ago;       // days before DeviceDays::newestDay, below MAX_DEVICE_BOOK_DAYS
  uint16_t seconds;  // capped at UINT16_MAX, about 18 hours
};

// The per-day seconds of the rows in the same device's DeviceBooks, in no order. 1,004 bytes.
struct DeviceDays {
  char deviceId[DEVICE_ID_SIZE];
  uint16_t count;
  // The newest day kept (days since 2000-01-01, the device's local dates); StatsMath::NO_DAY when empty.
  // Days MAX_DEVICE_BOOK_DAYS or more before it are left out.
  int32_t newestDay;
  // The newest day left out because the list was full; StatsMath::NO_DAY when none was. Every later day
  // is whole.
  int32_t cutDay;
  DeviceDay days[MAX_DEVICE_DAYS];
};
static_assert(sizeof(DeviceDays) <= 16 * 1024 - DEVICE_BOOKS_MAX_HEAP, "the days no longer fit what the parse gave up");

// The title and author of one book, from GET /api/v1/progress. StatsPull stores one per file record. 172 bytes.
struct BookTitle {
  char document[DOCUMENT_SIZE];
  char title[BOOK_TITLE_SIZE];  // empty until one is found
  char author[BOOK_AUTHOR_SIZE];
};

// utcOffsetMinutes: local time minus UTC, as StatsMath::utcOffsetMinutesAt gives it. The query's
// tz is its negation (JavaScript getTimezoneOffset), clamped to -840..720.
StatsSyncClient::Outcome fetchSummary(StatsSyncClient& client, Summary& out);
StatsSyncClient::Outcome fetchOverview(StatsSyncClient& client, int16_t utcOffsetMinutes, uint16_t days, Overview& out);
StatsSyncClient::Outcome fetchActivity(StatsSyncClient& client, int16_t utcOffsetMinutes, Activity& out);
// A document that is not a valid server key sends nothing and returns TRANSIENT.
StatsSyncClient::Outcome fetchBookActivity(StatsSyncClient& client, const char* document, int16_t utcOffsetMinutes,
                                           BookActivity& out);
// deviceId: a server device id, sent percent-encoded. since: Unix seconds; when not 0 the server
// lists only the days uploaded at or after it, which keeps the body small (the totals are whole
// either way, docs/API.md). 0 sends no since. An answer without the device returns NOT_FOUND: the
// device has no snapshot. An empty or over-long id sends nothing and returns TRANSIENT.
StatsSyncClient::Outcome fetchDeviceStats(StatsSyncClient& client, const char* deviceId, uint32_t since,
                                          DeviceStats& out);
// One page of GET /api/v1/stats/books?device_id=&limit=DEVICE_BOOKS_PAGE[&cursor=]. cursor: the
// previous page's next, or "" for the first page; sent percent-encoded. Required: an items array
// whose every item has a document and a stats object with sessions and seconds. Items without
// out.deviceId as device_id are skipped. title and author may be null or absent. Appends each
// item to out, which the caller cleared and named (deviceId): a document out already holds (either case) is skipped,
// and an item past MAX_DEVICE_BOOKS sets out.cut. next receives the answer's next cursor, or ""
// when it is null or absent (the last page).
// Unlike the other fetches, out is not cleared on a failure: the caller drops the whole fill. An
// empty or over-long id or cursor sends nothing and returns TRANSIENT.
// days, when given, receives the stats.daily seconds of every appended item; the caller cleared it with
// clearDeviceDays. A missing or malformed list, date or seconds adds nothing. Days after the day that
// follows today are left out: a wrong clock on the other device would push every real day out of the
// window. NO_DAY takes them all.
StatsSyncClient::Outcome fetchDeviceBooks(StatsSyncClient& client, const char* cursor, DeviceBooks& out,
                                          char (&next)[CURSOR_SIZE], DeviceDays* days = nullptr,
                                          int32_t today = StatsMath::NO_DAY);
// One page of GET /api/v1/progress?limit=PROGRESS_TITLES_LIMIT[&cursor=] (ProgressTitles.h holds its limits).
// Fills title and author of the first count entries of wanted, at most 32, whose bit is set in pending and whose
// document is on the page (either case), and clears the bit: the list has each document once, so a null title is
// final for this run. An item without a valid document is skipped. cursor: "" for the first page; on OK it receives
// the answer's next cursor, or "" on the last page. A 404 returns NOT_FOUND and marks nothing.
StatsSyncClient::Outcome fetchProgressTitles(StatsSyncClient& client, char (&cursor)[CURSOR_SIZE], BookTitle* wanted,
                                             size_t count, uint32_t& pending);
// Empties out for this device. deviceId is shorter than DEVICE_ID_SIZE.
void clearDeviceDays(DeviceDays& out, const char* deviceId);

}  // namespace statsParsers

#endif
