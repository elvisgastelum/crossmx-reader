#pragma once

#if CROSSMX_READING_STATS

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>

// The last progress record of the sync server that this device handled, per book: one it uploaded, one whose page it
// took over or already had, or one answered with "Stay here". The book sync moves the page or asks only for another
// record. A record that was only seen is not stored.
//
// File /.crosspoint/sync_seen_v1.bin, written as sync_seen_v1.tmp and then moved over the old file
// (Storage.replaceFile). Layout, little-endian:
//   Header, HEADER_SIZE (8) bytes: 0 u8 VERSION, 1..3 zero, 4 u32 record count
//   Records, count x RECORD_SIZE (32) bytes, the oldest change first:
//     0 doc[16] (binary document id)   16 i64 server timestamp, 0 when the server gave none
//    24 u32 FNV-1a 32-bit hash of the position text   28 u32 percentage in millionths
// A missing file, another version or a wrong size reads as no records, and the next remember() starts the file over.
namespace seenRecords {

constexpr char PATH[] = "/.crosspoint/sync_seen_v1.bin";
constexpr char TEMP_PATH[] = "/.crosspoint/sync_seen_v1.tmp";
// Storage.replaceFile's copy of the previous file; it is the state after a power cut between its steps.
constexpr char BACKUP_PATH[] = "/.crosspoint/sync_seen_v1.bin.bak";
constexpr uint8_t VERSION = 1;
constexpr size_t HEADER_SIZE = 8;
constexpr size_t RECORD_SIZE = 32;
// Past this many books the oldest record is dropped; that book then moves or asks once more.
constexpr uint32_t MAX_BOOKS = 256;

struct Record {
  int64_t timestamp = 0;
  uint32_t position = 0;
  uint32_t percentage = 0;
};

enum class Match : uint8_t { NONE, SAME, DIFFERENT };

// position is the KOSync progress text (an XPath), percentage 0.0 to 1.0.
Record make(const std::string& position, float percentage, int64_t timestamp);

// The timestamps count only when both are known; then the position alone decides.
bool same(const Record& a, const Record& b);

// The record the device handled last for the book. documentHash: 32 hex digits.
std::optional<Record> handled(const std::string& documentHash);

// Is this the record the device handled last for the book? NONE: none is stored. documentHash: 32 hex digits.
Match match(const std::string& documentHash, const Record& record);

// Stores the record for the book. False when it could not be written; the previous file then stays.
bool remember(const std::string& documentHash, const Record& record);

}  // namespace seenRecords

#endif
