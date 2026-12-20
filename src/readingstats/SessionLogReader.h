#pragma once

#if CROSSMX_READING_STATS

#include <HalStorage.h>

#include <cstddef>
#include <cstdint>
#include <memory>

// Reads the upstream session log (/.crosspoint/reading_sessions.jsonl, written by
// src/sync/ReadingSessionLog.cpp) one line at a time from a byte offset. It never
// writes the log and never holds more than one line in RAM.
//
// A caller keeps the offset() and logSize() of its last read. On the next read it
// passes that offset back: when the log is now smaller than the offset, the log was
// replaced, and reading starts again at 0 (the rule upload() follows). restarted()
// then tells the caller to drop what it built from the old log.
class SessionLogReader {
 public:
  static constexpr char LOG_PATH[] = "/.crosspoint/reading_sessions.jsonl";
  // Line limit of the upstream writer and upload(): a line must be shorter than this,
  // without its newline. Longer lines are skipped.
  static constexpr size_t MAX_LINE = 512;
  static constexpr size_t DOC_ID_LENGTH = 32;
  static constexpr size_t MAX_TITLE_BYTES = 80;
  // 2000-01-01. Sessions that start earlier were stamped before any clock was set.
  static constexpr int64_t MIN_DATED_START = 946684800;

  struct Session {
    char doc[DOC_ID_LENGTH + 1];      // 32 hex characters, as written
    char title[MAX_TITLE_BYTES + 1];  // empty when the line has none
    int64_t start;                    // Unix time; may be before MIN_DATED_START
    uint32_t seconds;                 // active reading seconds
    int16_t utcOffsetMinutes;         // clamped to -720..840
    uint16_t fromBp;                  // whole-book progress at the start, 0..10000
    uint16_t toBp;                    // whole-book progress at the end, 0..10000
    bool fromChip;                    // start came from the clock chip (clk)

    bool isDated() const { return start >= MIN_DATED_START; }
  };

  SessionLogReader() = default;
  ~SessionLogReader() { close(); }
  SessionLogReader(const SessionLogReader&) = delete;
  SessionLogReader& operator=(const SessionLogReader&) = delete;

  // Opens the log and seeks to offset. A missing log opens as empty (size 0).
  // Returns false only when the line buffer cannot be allocated or the log
  // exists but cannot be opened.
  bool open(size_t offset);

  // Reads the next valid session into out and moves offset() past its line.
  // Bad lines (not JSON, overlong, wrong fields) are skipped. Returns false at
  // the end of complete lines: an unfinished last line is left for a later read.
  bool next(Session& out);

  void close();

  // End of the last complete line read; pass it to the next open().
  size_t offset() const { return offset_; }
  // Log size when it was opened.
  size_t logSize() const { return size_; }
  // The offset given to open() was past the end of the log, so reading began at 0.
  bool restarted() const { return restarted_; }
  // Lines skipped as bad since open().
  size_t skippedLines() const { return skipped_; }
  // A read or seek failed since open(): next() then stopped before the end of the log.
  bool failed() const { return failed_; }

 private:
  bool readLine();

  HalFile file_;
  std::unique_ptr<char[]> line_;  // MAX_LINE + 1 bytes while open
  size_t offset_ = 0;
  size_t size_ = 0;
  size_t skipped_ = 0;
  bool restarted_ = false;
  bool failed_ = false;
};

#endif
