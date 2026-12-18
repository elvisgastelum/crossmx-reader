#pragma once

#if CROSSMX_READING_STATS
#include <cstddef>
#include <cstdint>

#include "StatsCache.h"

// "Stats on Sleep Screen" choice and the figures of the Full sleep page.
//
// The choice lives in its own file, so the upstream sleepScreen setting is never
// touched. File /.crosspoint/reading_stats_sleep.bin, 2 bytes:
//   0 u8 VERSION   1 u8 style (Style value)
// A missing or short file, another version byte or an unknown style reads as Off.
// Bump VERSION whenever the layout changes.
namespace readingstats::SleepStats {

constexpr char PATH[] = "/.crosspoint/reading_stats_sleep.bin";
constexpr uint8_t VERSION = 1;
constexpr size_t FILE_SIZE = 2;

// Stored values: never renumber, only append.
enum class Style : uint8_t { Off = 0, Full = 1, Band = 2 };
constexpr uint8_t STYLE_COUNT = 3;

// Off for anything but a valid file of this version.
Style decode(const uint8_t* bytes, size_t size);
Style load();
bool save(Style style);

// Translated name of a style, for the menu row and its popup.
const char* styleName(Style style);

// Text of the Full sleep page, formatted once before drawing. Labels point at
// translations; values are copies.
struct FullPage {
  static constexpr size_t kTextBytes = 64;
  static constexpr size_t kValueBytes = 24;
  static constexpr size_t kMaxBoxes = 3;

  struct Box {
    char value[kValueBytes] = {};
    const char* label = nullptr;
  };

  // Today, streak, 7-day avg and this week: only with a clock that reads a date.
  bool dated = false;
  char todayLabel[kTextBytes] = {};  // "Today · December 18, 2026"
  char todayValue[kValueBytes] = {};
  char streakLine[kTextBytes] = {};  // "of reading · 6-day streak"
  Box boxes[kMaxBoxes];
  uint8_t boxCount = 0;  // 7-day avg, this week, finished; finished alone undated
  // Current book; without one the page shows STR_RS_SLEEP_NO_BOOK.
  bool hasBook = false;
  char title[SessionLogReader::MAX_TITLE_BYTES + 1] = {};
  int8_t progress = -1;  // 0-99, or -1 when unknown
  char progressText[kValueBytes] = {};
};

// Fills page from the stats cache and the current book.
// hasClockChip: halClock.isAvailable(). today: StatsMath::today(), or NO_DAY.
// bookTitle: nullptr or empty when no book was opened. bookProgress: 0-100, or
// -1 when unknown; a book at 100% is finished, not in progress.
void fillFullPage(const StatsCache::Summary& summary, bool hasClockChip, int32_t today, const char* bookTitle,
                  int bookProgress, FullPage& page);

}  // namespace readingstats::SleepStats
#endif
