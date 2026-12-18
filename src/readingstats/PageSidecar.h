#pragma once

#if CROSSMX_READING_STATS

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

// Pages per minute times 10, rounded down. 0 when activeSeconds is 0.
constexpr uint32_t pagesPerMinuteTenths(const uint16_t forwardPages, const uint32_t activeSeconds) {
  return activeSeconds == 0 ? 0 : static_cast<uint32_t>(uint64_t{forwardPages} * 600 / activeSeconds);
}

}  // namespace PageSidecar

#endif
