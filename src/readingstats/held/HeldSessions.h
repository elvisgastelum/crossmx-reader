#pragma once

#if CROSSMX_READING_STATS

#include <cstddef>
#include <cstdint>

// Reading sessions that ended while the clock held no trusted date (the X4 has no clock chip). Each is
// kept with the raw system-clock stamp it started at and the power-on span that stamp belongs to, until
// a Wi-Fi sync dates it. Only then does it reach reading_pages.bin and reading_sessions.jsonl, so
// neither file ever holds an undated session.
//
// File /.crosspoint/reading_held_v1.bin, little-endian: 5 header bytes (magic "RSHD", format version),
// then records of u16 payload length, the payload, and the CRC-32 of the payload. The version is part
// of the file name, so firmware that predates this file, or has the feature off, never opens it.
//
// A record is made whole by its CRC. Reads step over anything that is not whole to the next whole
// record, wherever that is, so a damaged length field or a CRC failure in the middle loses only that
// record. What follows the last whole record is a torn tail or damage: reads stop there and the next
// append cuts it off. A file with another magic is moved aside to BAD_PATH and the store starts over; a
// file with our magic and another version is never touched. Every change to a record already stored is
// a rewrite: a full copy in a temp file, moved over the file with Storage.replaceFile, which keeps the
// old file as .bak until the new one is in place. After a cut between the two moves only the .bak
// exists, and every call here takes it back first. A record is therefore either old or new, never
// half-changed.
//
// One task at a time: the reader flush and the sync run in turn, never together.
namespace heldSessions {

constexpr char PATH[] = "/.crosspoint/reading_held_v1.bin";
constexpr char TEMP_PATH[] = "/.crosspoint/reading_held_v1.tmp";
constexpr char BACKUP_PATH[] = "/.crosspoint/reading_held_v1.bin.bak";
constexpr char BAD_PATH[] = "/.crosspoint/reading_held_v1.bad";  // a file under our name that is not ours
constexpr uint8_t VERSION = 1;
constexpr size_t HEADER_SIZE = 5;
constexpr size_t DOC_BYTES = 16;        // a 32-hex document id as bytes
constexpr size_t MAX_TITLE_BYTES = 80;  // the session log's title limit
constexpr size_t MAX_PATH_BYTES = 400;  // a longer path is held as empty; the log drops long paths too
constexpr size_t MAX_BATCH = 32;        // records one commit() call publishes

// Everything the reader flush computes from the live reader, plus the clock facts of the session start.
struct Held {
  int64_t rawStart = 0;     // raw system clock at the first counted page; > 0, unique within its span
  uint32_t span = 0;        // power-on span the raw stamp belongs to
  uint32_t generation = 0;  // SNTP step generation at the start (0 before any step)
  int64_t rawEnd = 0;       // raw system clock at the end
  uint32_t seconds = 0;     // active reading seconds
  uint16_t pages = 0;       // forward pages, as PageSidecar stores them
  uint16_t startBp = 0;     // whole-book progress, basis points
  uint16_t endBp = 0;
  // Provisional start from a manual clock setting; 0 until one is applied. Separate from datedStart.
  int64_t manualStart = 0;
  uint32_t manualGeneration = 0;  // offset generation manualStart was computed under; 0 with a manualStart: checked by
                                  // the 10-minute check (final)
  // The start commit() publishes; 0 while undated. Once set it is never changed, so a retry after a cut
  // keeps the date the first try chose.
  int64_t datedStart = 0;
  uint8_t logDoc[DOC_BYTES] = {};     // id written to the session log
  bool hasPluginDoc = false;          // false when the plugin event carries no document id
  uint8_t pluginDoc[DOC_BYTES] = {};  // binary content hash the reader.session event reports
  char title[MAX_TITLE_BYTES + 1] = {};
  char path[MAX_PATH_BYTES + 1] = {};
};

// 32 hex digits (either case) to DOC_BYTES bytes. False for any other text.
bool docFromHex(const char* hex, uint8_t out[DOC_BYTES]);

enum class Added : uint8_t {
  ADDED,      // stored
  DUPLICATE,  // a record with this span and raw start is already held; nothing written
  REJECTED,   // rawStart is 0 or negative, or the file has another version; nothing written
  FAILED,     // the write failed; the file keeps its earlier records
};

// Adds one record. Keeps the title to MAX_TITLE_BYTES on a character boundary.
Added append(const Held& held);

// Visits every intact record in file order, one at a time. visit returns false to stop. This is the
// read-time overlay for held sessions: a caller adds them to what it shows and never writes them into
// StatsCache. False when the file cannot be read; a missing file is true with no records.
using Visit = bool (*)(void* context, const Held& held);
bool forEach(Visit visit, void* context);

// Number of intact records, or 0 when the file cannot be read.
size_t count();

// The page count a held record would add to the sidecar, found by the start a reader may show for it:
// its dated start, or its manual start. The overlay for held sidecar pages. The last match wins.
bool findPages(int64_t start, uint16_t& pages);

// Sets manualStart = rawStart + offsetSeconds and manualGeneration on every record that is not dated, in
// one rewrite. False when it could not; the records are then all as before.
bool applyManualOffset(int64_t offsetSeconds, uint32_t generation);

// Chooses the start for an undated record, without side effects and cheap to call. Return false to
// leave the record held. A start outside 2000-01-01..UINT32_MAX is treated as false.
using DateFn = bool (*)(void* context, const Held& held, int64_t& datedStart);

// Sets manualStart and manualGeneration from `start` on every record that is not dated, in one rewrite. A
// record `start` declines keeps what it has. False when it could not; the records are then all as before.
bool applyManualStarts(DateFn start, void* context, uint32_t generation);

struct Commit {
  uint16_t published = 0;  // records moved to the sidecar and the log, and cleared from the file
  bool more = false;       // the batch was full: call again
  bool ok = true;          // false when a step failed; what is left is safe to retry
};

// Publishes up to MAX_BATCH records in one pass:
//   1. choose the batch: records already dated, then records date() accepts, in file order;
//   2. one rewrite stores the new dated starts;
//   3. for each record, its sidecar line, then its log line, each skipped when already there;
//   4. one rewrite drops the published records.
// A cut or failure after any step leaves the next call to carry on: a dated record keeps its start, a
// sidecar line or log line already written is found by its start and not written again.
// Call it before TLS starts and before the framebuffer loan: it needs the heap and the SD card only.
//
// `published`, when given, runs once for each record right after its session log line was appended, with the
// start the line carries. A record whose line an earlier, cut call already wrote does not run it again, so
// a session is announced at most once: a cut between the line and the callback loses the announcement, never
// doubles it. It runs on the calling task with the held file open for reading: it must not touch that file.
using PublishedFn = void (*)(void* context, const Held& held, int64_t datedStart);
Commit commit(DateFn date, void* context, PublishedFn published = nullptr, void* publishedContext = nullptr);

}  // namespace heldSessions

#endif
