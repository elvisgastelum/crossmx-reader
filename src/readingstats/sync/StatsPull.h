#pragma once

#if CROSSMX_READING_STATS

#include <cstddef>
#include <cstdint>

#include "StatsParsers.h"
#include "StatsSyncClient.h"

class SyncRequest;

// The stats refresh, and the SD cache of what it fetched from CrossPoint Sync. The shared sync
// process runs its two halves as steps (StatsSteps.h); only host tests call refresh() itself.
// Screens start a sync with StatsNetSession::refresh, then read the cache with the functions
// below, which work offline.
//
// refresh() order: the upstream extensions probe (StatsSyncClient::offered, with the doc
// hash of the newest session-log line; when it does not offer them, one more GET of the same
// URL tells why), readingSessionLog::upload, StatsUploader::upload
// (counters/*, only changed snapshots), then the GETs: summary, overview, activity, then the
// snapshot of each other device the summary just fetched lists (GET /stats/global?device_id=,
// never this device's statsDeviceId), at most MAX_OTHER_DEVICES, in the summary's order, then
// the book rows of the same devices in the same order (GET /stats/books?device_id=,
// DEVICE_BOOKS_PAGE items a page, at most MAX_DEVICE_BOOK_PAGES pages each; the same answers
// carry the books' days), and last the
// activity of up to MAX_BOOKS local books, most recently read first. The client uses
// StatsSyncClient::Mode::REFRESH, so endpoints marked unsupported are tried again and a
// success clears their mark; sleep sync keeps skipping them. After a 401, a failed cache
// write, or two GETs in a row without a usable answer (a 404 does not count), the rest are
// not sent.
//
// Each section of the cache is replaced only by a successful GET of its own endpoint. A
// failed GET keeps the section from the last refresh, and a failed refresh keeps every
// section. A book the server answers 404 for (it does not know it), or one no longer among the
// MAX_BOOKS most recently read, is dropped; when the local stats cache cannot be read, every cached book
// is kept. Devices work the same way: one the server answers NOT_FOUND for (absent from the answer,
// or a 404) or one the new summary no longer lists is dropped. Every cached device is kept, with
// its skipped count, when the summary GET fails, the clock is not set or there is no memory for
// the device list. Book rows follow the same rules, except the clock: they need none. A device's
// rows and their days are replaced together, only when every page of them succeeded.
//
// File PATH, written as TEMP_PATH and moved over the old one (Storage.replaceFile). After a
// power loss between the two moves, BACKUP_PATH is read. Little-endian:
//   Header, HEADER_SIZE (12) bytes, then the account (SyncRequest::account()):
//     0 u8 VERSION   1..3 zero   4 u16 account length   6..11 zero
//   Records until the end of the file, each RECORD_HEADER_SIZE (12) bytes then its payload:
//     0 u8 Kind   1..3 zero   4 u32 time fetched (Unix seconds; 0 when the clock was not set)
//     8 u32 FNV-1a of the payload
//   The payload of every kind but STATE is its statsParsers struct as it is in memory (the parsers
//   zero it first, so padding is zero); its size is fixed
//   per kind. Order: SUMMARY, OVERVIEW and ACTIVITY at most once each, then up to
//   MAX_OTHER_DEVICES DEVICE (DeviceStats), then up to MAX_OTHER_DEVICES DEVICE_BOOKS
//   (DeviceBooks), each followed by the DEVICE_DAYS (DeviceDays) of the same device, then up to
//   MAX_BOOKS BOOK_ACTIVITY, then up to MAX_BOOK_TITLES BOOK_TITLE (BookTitle), oldest first, then exactly one
//   STATE record, last:
//     0 u8 State of the last refresh   1 u8 devices skipped (Info::devicesSkipped)   2..3 zero
//     4 u32 last refresh time   8 u32 time of the last refresh that returned OK and was not cut (0: none, or
//     no clock)
// A file with another version, another account, an unknown kind or a size that does not add
// up reads as no cache. A bad checksum makes its record read as not cached, and before a
// rewrite makes the whole old file count as no cache. Bump VERSION when this layout or any of the eight
// statsParsers structs changes; StatsPull.cpp pins their sizes with static_asserts.
//
// Every reader opens the file on each call: call them on the task that runs refresh().
namespace StatsPull {

// The state a stats screen shows.
enum class State : uint8_t {
  NOT_SET_UP,      // no sync account set
  NEVER_SYNCED,    // set up, but no refresh has been recorded for this account
  SIGN_IN_FAILED,  // the server answered 401
  UNSUPPORTED,     // a KOSync server, or the server lacks the extensions or the stats GETs (404)
  FAILED,          // no connection, timeout, 5xx or an unusable answer
  NO_SESSIONS,     // the session log is empty: Refresh sends nothing
  OK,              // at least one GET succeeded
};

constexpr char PATH[] = "/.crosspoint/reading_stats_server.bin";
constexpr char TEMP_PATH[] = "/.crosspoint/reading_stats_server.tmp";
constexpr char BACKUP_PATH[] = "/.crosspoint/reading_stats_server.bin.bak";
constexpr uint8_t VERSION = 6;
constexpr size_t HEADER_SIZE = 12;
constexpr size_t RECORD_HEADER_SIZE = 12;
constexpr size_t STATE_SIZE = 12;
// Per-book activity is fetched for this many local books: each is one more request and
// about 1.4 KB on the SD card.
constexpr size_t MAX_BOOKS = 8;
// Other devices whose snapshot is fetched and cached: each is one more request and about
// 0.5 KB on the SD card.
constexpr size_t MAX_OTHER_DEVICES = statsParsers::MAX_DEVICES;
// The days of the other devices' books take 1,004 bytes and a record header, 1,016 bytes a device, 8,128
// bytes for MAX_OTHER_DEVICES: each device keeps MAX_DEVICE_DAYS (240) entries of 4 bytes over all its
// books. One entry for every device, book and day (8 x 32 x 84) would take 86,016 bytes.
constexpr size_t DEVICE_DAYS_BYTES = RECORD_HEADER_SIZE + sizeof(statsParsers::DeviceDays);
static_assert(DEVICE_DAYS_BYTES == 1016 && DEVICE_DAYS_BYTES * MAX_OTHER_DEVICES == 8128);
// Pages of book rows asked of each other device: enough for MAX_DEVICE_BOOKS rows and one more
// page to see the list end. A device with more pages is cached as cut.
constexpr size_t MAX_DEVICE_BOOK_PAGES = statsParsers::MAX_DEVICE_BOOKS / statsParsers::DEVICE_BOOKS_PAGE + 1;
// Titles from the progress list (ProgressTitles.h), 184 bytes each on the SD card: one for every book the activity can
// hold. No refresh fetches or drops them; past the cap the oldest goes first.
constexpr size_t MAX_BOOK_TITLES = statsParsers::MAX_ACTIVITY_BOOKS;
// The days asked of /stats/overview: the server's default and the parser's limit.
constexpr uint16_t OVERVIEW_DAYS = statsParsers::MAX_OVERVIEW_DAYS;

// Append only: the byte is stored. The file order is not this order: DEVICE, DEVICE_BOOKS,
// DEVICE_DAYS, BOOK_ACTIVITY and BOOK_TITLE come before STATE.
enum class Kind : uint8_t {
  SUMMARY,
  OVERVIEW,
  ACTIVITY,
  BOOK_ACTIVITY,
  STATE,
  DEVICE,
  DEVICE_BOOKS,
  DEVICE_DAYS,
  BOOK_TITLE
};

struct Info {
  State state = State::NEVER_SYNCED;  // of the last recorded refresh
  uint32_t refreshedAt = 0;           // time of that refresh; 0 when the clock was not set
  uint32_t syncedAt = 0;              // time of the last refresh that returned OK and was not cut
  bool hasSummary = false;
  bool hasOverview = false;
  bool hasActivity = false;
  uint32_t summaryAt = 0;  // time each section was fetched
  uint32_t overviewAt = 0;
  uint32_t activityAt = 0;
  uint8_t bookCount = 0;        // BOOK_ACTIVITY records, for readBookActivity
  uint8_t deviceCount = 0;      // DEVICE records, for readDeviceStats
  uint8_t deviceBookCount = 0;  // DEVICE_BOOKS records, for readDeviceBooks and readDeviceDays
  // Other devices whose snapshot was not fetched, as of the last refresh with a clock whose
  // summary GET succeeded: past the summary's list of statsParsers::MAX_DEVICES (this device
  // may be among them), or listed without an id. Saturates at 255.
  uint8_t devicesSkipped = 0;
};

// The state before any refresh: NOT_SET_UP, UNSUPPORTED for a KOSync server, the cached
// state, then NO_SESSIONS for an empty log, else NEVER_SYNCED. Reads the SD card only.
State state();

// What refresh() would return without sending anything: NOT_SET_UP, UNSUPPORTED for a
// KOSync server or NO_SESSIONS, else OK when a refresh can start. Reads the end of the log.
State precheck();

// Runs one Refresh as described above and records it in the cache. Blocks for every
// request. The caller has Wi-Fi up and, on the C3, holds the FrameBufferLoan that sync
// lives in. Nothing is sent and nothing recorded for NOT_SET_UP, NO_SESSIONS, a KOSync
// server, or when sync is not ready (FAILED).
// Heap: the cache writer (two open files and a record index, under 1 KB) for the whole
// refresh; StatsUploader's blocks; then at most one statsParsers struct (Activity, about
// 3 KB) beside the parser's own block, freed before the next request, plus the book list
// (about 0.4 KB) during the per-book GETs and the device id list (about 0.3 KB) from the
// summary GET to the end of the device-book GETs, and one block of the device book rows
// (about 5.8 KB plus two page cursors, about 6 KB) and one of their days (1 KB, taken out of the
// parser's block: statsParsers::DEVICE_BOOKS_MAX_HEAP) during those GETs. When the connection drops
// between two of them, the new TLS handshake runs beside those 7 KB; before the days it was 6 KB.
State refresh(SyncRequest& sync);

// The probe of refresh() alone: precheck()'s states, FAILED when sync is not ready, else what the
// server answered: OK, UNSUPPORTED, SIGN_IN_FAILED or FAILED. Records nothing.
State probe(SyncRequest& sync);

// True once the caller's time limit or stop keeps further requests from being sent.
using CutFn = bool (*)();

// refresh() without its two uploads, for a caller that ran them. offer: what probe() answered
// earlier in the same run, so it is not asked again; with NEVER_SYNCED or FAILED it is asked here.
// When cut (may be null) ended it before any answer, the cache keeps the state it had.
State download(SyncRequest& sync, StatsSyncClient::Mode mode, State offer, CutFn cut);

// Header and STATE record. False when there is no valid cache for the configured account.
bool loadInfo(Info& out);
// One section. False when it is not cached; out is then zeroed. fetchedAt may be null.
bool loadSummary(statsParsers::Summary& out, uint32_t* fetchedAt = nullptr);
bool loadOverview(statsParsers::Overview& out, uint32_t* fetchedAt = nullptr);
// Activity is about 3 KB and BookActivity about 1.4 KB: allocate them, not on a task stack.
bool loadActivity(statsParsers::Activity& out, uint32_t* fetchedAt = nullptr);
// The index-th BOOK_ACTIVITY record (0 .. Info::bookCount - 1), most recently read first.
bool readBookActivity(size_t index, statsParsers::BookActivity& out, uint32_t* fetchedAt = nullptr);
// The record whose document matches, in either case.
bool findBookActivity(const char* document, statsParsers::BookActivity& out, uint32_t* fetchedAt = nullptr);
// The index-th DEVICE record (0 .. Info::deviceCount - 1), in the summary's order. Never this
// device. fetchedAt is when the snapshot was fetched, not out.device.updatedAt.
bool readDeviceStats(size_t index, statsParsers::DeviceStats& out, uint32_t* fetchedAt = nullptr);
// The index-th DEVICE_BOOKS record (0 .. Info::deviceBookCount - 1), in the summary's order. Never
// this device. DeviceBooks is about 5.8 KB: allocate it.
bool readDeviceBooks(size_t index, statsParsers::DeviceBooks& out, uint32_t* fetchedAt = nullptr);
// The days of the rows readDeviceBooks(index) gives, fetched with them. 1 KB: allocate it.
bool readDeviceDays(size_t index, statsParsers::DeviceDays& out);

// Calls visit for every cached title from the progress list, oldest first. No heap beyond the file.
using BookTitleVisitor = void (*)(const statsParsers::BookTitle& title, void* context);
void forEachBookTitle(BookTitleVisitor visit, void* context);
// Rewrites the cache with the entries of titles that have one added; everything else, the STATE record too, stays as
// it is. False, with the old file kept, when there is no valid cache for the account or the write fails. Heap: the
// cache writer, under 1 KB.
bool saveBookTitles(const statsParsers::BookTitle* titles, size_t count);

}  // namespace StatsPull

#endif
