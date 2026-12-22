#pragma once

#if CROSSMX_READING_STATS

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>

// What a sync left open for one book: the newest remote position that was fetched but not yet applied or asked
// about, and the position from before an automatic move ("Go back").
//
// Call from the loop task only. The file holds one book: a write for another book replaces everything. The store does
// not watch the reader, so the caller must report pageRead() and bookLeft(); otherwise Go back never ends. The
// session log and the stats upload state are never touched.
//
// `book` is the book's document id under the configured match method.
//
// File /.crosspoint/pending_position.bin, written as pending_position.tmp and then moved over the old file
// (Storage.replaceFile). One record of FILE_SIZE (368) bytes, little-endian:
//     0 u8 VERSION
//     1 u8 flags (bit0 remote, bit1 move, bit2 the old position has a text offset, bit3 the remote position has page
//       hints, bit4 the hints have a paragraph)
//     2 u8 pages read since the move
//     3 u8 zero
//     4 book id[32]
//    36 remote document id[32]
//    68 float remote percentage
//    72 i64 remote timestamp
//    80 remote progress[256], NUL-terminated, zero padded
//   336 u16 hint spine index    338 u16 hint page    340 u16 hint page count    342 u16 hint paragraph
//   344 u16 old spine index     346 u16 old page     348 u16 old page count     350 u16 zero
//   352 u32 old text offset
//   356 float old percentage    360 float new percentage
//   364 u32 CRC-32 of bytes 0..363
// Cleared parts are zero. A file of another version or size, or a damaged one, is removed. With nothing left to keep
// there is no file.
namespace pendingPosition {

constexpr char PATH[] = "/.crosspoint/pending_position.bin";
constexpr char TEMP_PATH[] = "/.crosspoint/pending_position.tmp";
// Storage.replaceFile's copy of the previous file; it is the state after a power cut between its steps.
constexpr char BACKUP_PATH[] = "/.crosspoint/pending_position.bin.bak";
constexpr uint8_t VERSION = 1;
constexpr size_t FILE_SIZE = 368;
constexpr size_t DOC_LENGTH = 32;
constexpr size_t MAX_PROGRESS = 255;
// Go back ends when this many pages were read after the move.
constexpr uint8_t GO_BACK_PAGES = 2;

// The page hints of KOReaderRichPosition: where to open when the progress text does not map. Its own XPath is not kept;
// the progress text is the anchor.
struct PageHints {
  uint16_t spineIndex = 0;
  uint16_t pageNumber = 0;
  uint16_t totalPages = 0;
  std::optional<uint16_t> paragraphIndex;

  bool operator==(const PageHints&) const = default;
};

struct RemotePosition {
  std::string document;  // the record's own id: 32 hex digits, can differ from the book's configured id
  std::string progress;  // KOSync progress text
  float percentage = 0;  // 0.0 to 1.0
  int64_t timestamp = 0;
  std::optional<PageHints> hints;

  bool operator==(const RemotePosition&) const = default;
};

struct Move {
  // The old position, as EpubReaderUtils::saveProgress takes it.
  uint16_t spineIndex = 0;
  uint16_t pageNumber = 0;
  uint16_t pageCount = 0;
  std::optional<uint32_t> visibleTextOffset;
  float oldPercentage = 0;  // 0.0 to 1.0
  float newPercentage = 0;
};

enum class Leave : uint8_t { SLEEP, HOME, OTHER_BOOK };

// The setters and clearers return false when storage failed. keepRemote and recordMove also refuse (false, previous
// state kept) an id that is not DOC_LENGTH long or a progress text that does not fit; it is never cut. Clearing what
// is not there, or belongs to another book, succeeds and writes nothing.

// The last call wins, timestamps are not compared; a move of the same book stays. An identical record writes nothing.
bool keepRemote(const std::string& book, const RemotePosition& remote);
bool loadRemote(const std::string& book, RemotePosition& out);
// The position was applied or the user answered.
bool clearRemote(const std::string& book);

// Replaces an older move, restarts the page count and clears the kept remote position in the same write.
bool recordMove(const std::string& book, const Move& move);
bool loadMove(const std::string& book, Move& out);
bool moveUsed(const std::string& book);
// `book` was opened: ends a move of any other book. A kept remote position stays.
bool endOtherMove(const std::string& book);

// True while Go back may still be offered, also when the file could not be read or written: call again at the next
// page. False when there is none (any more).
bool pageRead(const std::string& book);
// SLEEP keeps the move and touches no file; HOME and OTHER_BOOK end it. A kept remote position always stays.
bool bookLeft(const std::string& book, Leave leave);

}  // namespace pendingPosition

#endif
