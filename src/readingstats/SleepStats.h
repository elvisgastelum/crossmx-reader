#pragma once

#if CROSSMX_READING_STATS
#include <cstddef>
#include <cstdint>

#include "StatsCache.h"

// Stats style of the sleep screen and the figures of the Full sleep page.
//
// The style lives in its own file, so upstream sleepScreen keeps its values
// 0..8 and flag-off builds read an unchanged settings file. File
// /.crosspoint/reading_stats_sleep.bin, 2 bytes:
//   0 u8 VERSION   1 u8 style (Style value)
// A missing or short file, another version byte or an unknown style reads as Off.
// Bump VERSION whenever the layout changes.
namespace readingstats::SleepStats {

constexpr char PATH[] = "/.crosspoint/reading_stats_sleep.bin";
constexpr uint8_t VERSION = 1;
constexpr size_t FILE_SIZE = 2;

// Stored values: never renumber, only append. Off: upstream sleepScreen
// decides. Full: the stats page. CoverBand: the band over the book cover.
// CustomBand: the band over the custom sleep image.
enum class Style : uint8_t { Off = 0, Full = 1, CoverBand = 2, CustomBand = 3 };
constexpr uint8_t STYLE_COUNT = 4;

// Off for anything but a valid file of this version.
Style decode(const uint8_t* bytes, size_t size);
Style load();
bool save(Style style);

// Display > Sleep Screen lists the upstream sleepScreen values 0..8, then
// these three options. Mirrors CrossPointSettings (checked in SettingsActivity).
constexpr uint8_t kUpstreamModeCount = 9;  // SLEEP_SCREEN_MODE_COUNT
constexpr uint8_t kUpstreamCustom = 2;     // SLEEP_SCREEN_MODE::CUSTOM
constexpr uint8_t kUpstreamCover = 3;      // SLEEP_SCREEN_MODE::COVER
constexpr uint8_t kUpstreamDark = 0;       // SLEEP_SCREEN_MODE::DARK, the default
// QUICK_RESUME and the two transparent modes (6..8) return before the stats
// hook in SleepActivity::onEnter, so no stats style shows with them.
constexpr uint8_t kFirstModeWithoutStats = 6;
constexpr uint8_t kStatsOption = kUpstreamModeCount;      // "Statistics": Full
constexpr uint8_t kCustomStatsOption = kStatsOption + 1;  // "Custom + Statistics": CustomBand
constexpr uint8_t kCoverStatsOption = kStatsOption + 2;   // "Cover + Statistics": CoverBand
constexpr uint8_t kOptionCount = kStatsOption + 3;

// The list position of the stored pair: the option that is shown on sleep. A
// value out of range shows the first option.
constexpr uint8_t optionFor(const uint8_t sleepScreen, const Style style) {
  if (sleepScreen >= kUpstreamModeCount) return 0;
  if (sleepScreen >= kFirstModeWithoutStats) return sleepScreen;
  switch (style) {
    case Style::Full:
      return kStatsOption;
    case Style::CustomBand:
      return kCustomStatsOption;
    case Style::CoverBand:
      return kCoverStatsOption;
    default:
      return sleepScreen;
  }
}

struct Choice {
  uint8_t sleepScreen;
  Style style;
};

// What a list position stores. An upstream option clears the stats style.
// Statistics keeps sleepScreen unless that mode hides stats, then sets Dark;
// the mixed options set it to Custom or Cover, so a flag-off build shows that
// image. A position out of range keeps both.
constexpr Choice choiceFor(const uint8_t option, const uint8_t sleepScreen, const Style style) {
  if (option < kUpstreamModeCount) return {option, Style::Off};
  if (option == kStatsOption) {
    return {sleepScreen < kFirstModeWithoutStats ? sleepScreen : kUpstreamDark, Style::Full};
  }
  if (option == kCustomStatsOption) return {kUpstreamCustom, Style::CustomBand};
  if (option == kCoverStatsOption) return {kUpstreamCover, Style::CoverBand};
  return {sleepScreen, style};
}

// Style to store when "Set as sleep screen" makes sleepScreen Custom. If
// a stats option shows now, it becomes Custom + Statistics, so the picked image
// shows with the band. Any other option becomes plain Custom, as upstream: a
// style left under Quick Resume or a transparent mode is cleared.
constexpr Style styleForSleepImage(const uint8_t sleepScreen, const Style style) {
  return optionFor(sleepScreen, style) >= kStatsOption ? Style::CustomBand : Style::Off;
}

// Sync On Sleep dates held sessions after the sleep screen is drawn, and its framebuffer loans hand back a
// white buffer. Redraw the stats page once, after the last loan, only when dating moved sessions into the
// log and a stats page is what this sleep shows: never for Quick Resume or the modes that hide stats.
constexpr bool redrawAfterDating(const uint16_t published, const bool quickResume, const uint8_t sleepScreen,
                                 const Style style) {
  return published > 0 && !quickResume && style != Style::Off && sleepScreen < kFirstModeWithoutStats;
}

// Call before "Set as sleep screen" sets Custom, whenever upstream sets it.
// Saves styleForSleepImage() when it differs from the stored style.
void keepStatsWithSleepImage(uint8_t sleepScreen);

// Translated name of a stats style; empty for Off.
const char* styleName(Style style);

// Text of the Full sleep page, formatted once before drawing. Labels point at
// translations; values are copies.
struct FullPage {
  static constexpr size_t kTextBytes = 64;
  static constexpr size_t kValueBytes = 24;
  static constexpr size_t kMaxBoxes = 3;
  static constexpr size_t kAuthorBytes = 96;

  struct Box {
    char value[kValueBytes] = {};
    const char* label = nullptr;
  };

  // Today, streak, 7-day avg and this week: only while the date is known.
  bool dated = false;
  char todayLabel[kTextBytes] = {};  // "Today · December 18, 2026"
  char todayValue[kValueBytes] = {};
  char streakLine[kTextBytes] = {};  // "of reading · 6-day streak"
  Box boxes[kMaxBoxes];
  uint8_t boxCount = 0;  // 7-day avg, this week, finished; finished alone undated
  // Current book; without one the page shows STR_RS_SLEEP_NO_BOOK.
  bool hasBook = false;
  char title[SessionLogReader::MAX_TITLE_BYTES + 1] = {};
  char author[kAuthorBytes] = {};  // only on the wake splash; empty on the sleep page
  int8_t progress = -1;            // 0-100 (100 only on the wake splash), or -1 when unknown
  char progressText[kValueBytes] = {};
  // One line for an estimated or unknown date; a translation, nullptr for none.
  const char* note = nullptr;
};

// Fills page from the stats cache and the current book.
// hasClockChip: whether the date is known (readingstats::datesKnown). today:
// localStats::today().day, or NO_DAY. bookTitle: nullptr or empty when no book was
// opened. bookProgress: 0-100, or -1 when unknown; a finished book
// (StatsMath::isFinished) is not in progress. The rounded page-end percent can reach
// 98 up to a page before the session log does. note: readingstats::dateNote(), kept in page.note.
void fillFullPage(const StatsCache::Summary& summary, bool hasClockChip, int32_t today, const char* bookTitle,
                  int bookProgress, FullPage& page, const char* note = nullptr);

// The book of the wake splash; progress 0-100, or -1 when unknown.
struct SplashBook {
  const char* title;
  const char* author;
  int progress;
};

// The page of the wake splash: the figures of the Full page and the book about to open, a finished one too.
// book: nullptr when waking to Home, which leaves the book part out.
void fillSplashPage(const StatsCache::Summary& summary, bool datesKnown, int32_t today, const SplashBook* book,
                    FullPage& page, const char* note = nullptr);

}  // namespace readingstats::SleepStats
#endif
