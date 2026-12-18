#pragma once

#if CROSSMX_READING_STATS

#include <HalStorage.h>

#include <cstddef>
#include <cstdint>

// Forward page turns per reading session, stored next to the session log in
// /.crosspoint/reading_pages.bin. Layout, little-endian:
//   byte 0       format version (VERSION)
//   then 6 bytes per session: uint32 session start (Unix seconds, the "start"
//   of the matching reading_sessions.jsonl line) and uint16 forward pages.
// The file is never trimmed, like the session log it joins to.
// A file with another version byte is started over on the next append.
namespace PageSidecar {

constexpr char PATH[] = "/.crosspoint/reading_pages.bin";
constexpr uint8_t VERSION = 1;
constexpr size_t RECORD_SIZE = 6;

// Adds one record. Writes nothing and returns false when sessionStart is not
// in 1..UINT32_MAX or the file cannot be written.
bool append(int64_t sessionStart, uint16_t forwardPages);

// Reads the page count of the session that started at sessionStart; the last
// matching record wins. Returns false when there is none, for example for
// sessions read before this feature. Reads the whole file on every call.
bool find(int64_t sessionStart, uint16_t& forwardPages);

// Same answers as find() for many lookups, without reading the whole file for
// each one. For a full stats cache rebuild, which looks up every session in log
// order.
//
// Records are written in flush order, just before their log line, so starts
// rise unless the clock went back. open() reads the file once and notes its
// runs of rising starts. A start can occur at most once in a run, so the
// newest run that holds a start holds its last record. find() checks only the
// runs whose start range holds sessionStart, newest first: the run under the
// cursor is read forward in order, other runs by binary search, and a hit in a
// later run moves the cursor there. A rebuild in log order reads the file about
// twice in all. Out-of-order lookups cost a binary search each.
// Past MAX_RUNS runs the oldest ones are folded into one unsorted head, and a
// lookup that lands in the head calls PageSidecar::find. A failed open or read
// also falls back to PageSidecar::find.
// The file must not change while the cursor is open.
class Cursor {
 public:
  static constexpr size_t MAX_RUNS = 8;

  Cursor() = default;
  ~Cursor() { close(); }
  Cursor(const Cursor&) = delete;
  Cursor& operator=(const Cursor&) = delete;

  // Reads the file once. With no file or another version byte, find() reports
  // no records, like PageSidecar::find.
  void open();
  void close();
  bool find(int64_t sessionStart, uint16_t& forwardPages);

 private:
  enum class Mode : uint8_t { CLOSED, EMPTY, INDEXED, FALLBACK };
  struct Run {
    uint32_t first;     // index of the first record
    uint32_t minStart;  // start of the first record
    uint32_t maxStart;  // start of the last record
  };
  static constexpr size_t CHUNK_RECORDS = 16;

  bool readRecord(uint32_t index, uint32_t& start, uint16_t& pages);
  bool scan(size_t run, uint32_t start, uint16_t& pages, bool& found);
  bool search(size_t run, uint32_t start, uint32_t& index, uint16_t& pages, bool& found);
  uint32_t runEnd(size_t run) const;
  bool fallBack(int64_t sessionStart, uint16_t& forwardPages);

  HalFile file;
  Run runs[MAX_RUNS] = {};
  uint8_t chunk[RECORD_SIZE * CHUNK_RECORDS] = {};
  uint32_t chunkFirst = 0;  // index of chunk's first record
  uint32_t chunkCount = 0;  // records held in chunk
  uint32_t records = 0;     // whole records in the file
  uint32_t next = 0;        // cursor: index of the next record to read in order
  uint64_t floor = 0;       // every record of the cursor's run before next is below this
  uint8_t runCount = 0;
  bool mixedHead = false;  // runs[0] holds folded runs and is not in order
  Mode mode = Mode::CLOSED;
};

// Pages per minute times 10, rounded down. 0 when activeSeconds is 0.
constexpr uint32_t pagesPerMinuteTenths(const uint16_t forwardPages, const uint32_t activeSeconds) {
  return activeSeconds == 0 ? 0 : static_cast<uint32_t>(uint64_t{forwardPages} * 600 / activeSeconds);
}

}  // namespace PageSidecar

#endif
