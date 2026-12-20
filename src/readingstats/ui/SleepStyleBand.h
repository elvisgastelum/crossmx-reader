#pragma once

#if CROSSMX_READING_STATS
#include <I18n.h>

#include <cstdint>
#include <cstdio>
#include <functional>
#include <string>

#include "SleepStyleFull.h"
#include "readingstats/SleepStats.h"
#include "readingstats/StatsCache.h"
#include "readingstats/StatsMath.h"

class GfxRenderer;

namespace readingstats {

// Text of the band sleep screens (design preview 4-extras.html, style B): a
// white band at the bottom of the book cover or the custom sleep image. Labels
// point at translations; values are copies.
struct SleepBand {
  static constexpr uint8_t kMaxCells = 3;

  struct Cell {
    char value[SleepStats::FullPage::kValueBytes] = {};
    const char* label = nullptr;
  };

  // Today and streak, only with a clock that reads a date.
  char dateLine[SleepStats::FullPage::kTextBytes] = {};  // "Today · December 18, 2026"
  Cell cells[kMaxCells];
  uint8_t cellCount = 0;  // today, streak, book %
  // Shown alone instead of the date and cells: no book, no image, or nothing to show.
  const char* message = nullptr;
  // One line under the cells for an estimated or unknown date; nullptr for none.
  const char* note = nullptr;
};

// What the band is drawn over.
enum class SleepBandImage : uint8_t { Cover, Custom };

// Fills band from the stats cache. hasClockChip, today and note as in fillFullPage().
// showFigures: false shows only STR_RS_SLEEP_NO_BOOK (Cover + band without an
// open book); the custom image needs no book. bookProgress: 0-100, or -1 when
// unknown or no book is open. scratch holds the Full page figures the band reuses.
// days: the StatsSource figures (all devices when cached) for today, streak and
// the Full page; nullptr keeps this device's figures from summary.
inline void fillSleepBand(const StatsCache::Summary& summary, const bool hasClockChip, const int32_t today,
                          const bool showFigures, const int bookProgress, SleepStats::FullPage& scratch,
                          SleepBand& band, const StatsMath::ScreenDays* days = nullptr, const char* note = nullptr) {
  band = SleepBand{};
  if (!showFigures) {
    band.message = tr(STR_RS_SLEEP_NO_BOOK);
    return;
  }
  SleepStats::fillFullPage(summary, hasClockChip, today, nullptr, -1, scratch);
  StatsMath::ScreenDays localDays;
  if (days != nullptr) {
    applySleepDays(*days, scratch);
  } else if (scratch.dated && summary.screenDays(hasClockChip, today, localDays)) {
    days = &localDays;
  }
  if (scratch.dated && days != nullptr) {
    snprintf(band.dateLine, sizeof(band.dateLine), "%s", scratch.todayLabel);
    snprintf(band.cells[band.cellCount].value, sizeof(band.cells[0].value), "%s", scratch.todayValue);
    band.cells[band.cellCount++].label = tr(STR_RS_TODAY_SHORT);
    snprintf(band.cells[band.cellCount].value, sizeof(band.cells[0].value), "%u",
             static_cast<unsigned>(days->currentStreak));
    band.cells[band.cellCount++].label = tr(STR_RS_CURRENT_STREAK);
  }
  if (bookProgress >= 0) {
    snprintf(band.cells[band.cellCount].value, sizeof(band.cells[0].value), "%d%%",
             bookProgress > 100 ? 100 : bookProgress);
    band.cells[band.cellCount++].label = tr(STR_RS_OF_THIS_BOOK);
  }
  band.note = note;
  if (band.cellCount == 0) band.message = tr(STR_SLEEPING);
}

// No cover or custom image to draw: the band says so instead of its figures.
inline void setSleepBandNoImage(SleepBand& band, const SleepBandImage image) {
  band.dateLine[0] = '\0';
  band.cellCount = 0;
  band.note = nullptr;
  band.message = image == SleepBandImage::Cover ? tr(STR_RS_SLEEP_NO_COVER) : tr(STR_RS_SLEEP_NO_IMAGE);
}

enum class SleepBandResult : uint8_t {
  Failed,  // nothing shown: the caller draws the upstream sleep screen
  Shown,   // the cover path ran with the band in its frame
  Drawn,   // a white page with the band is in the framebuffer: the caller shows it
};

// Cover + band or Custom + band sleep screen, in portrait. Reads the stats
// first and returns Failed, before anything is shown, when they cannot be read
// or memory is short. drawImage (upstream renderCoverSleepScreen or
// renderCustomSleepScreen) draws and shows the image while the band is active,
// so the hooks below add the band. Without an image, both only clean to white
// (hooks) and the band page follows. The cover needs an open book: without
// one, cleanScreen cleans to white first.
SleepBandResult drawSleepStyleBand(GfxRenderer& renderer, SleepBandImage image, const std::string& bookPath,
                                   const std::function<void()>& drawImage, const std::function<void()>& cleanScreen);

// Hooks in upstream SleepActivity; each does nothing unless the band is active.
bool sleepBandActive();
// Into the B/W frame, after the cover and before any refresh.
void drawSleepBand(const GfxRenderer& renderer);
// Into a gray plane, after the cover: the band area keeps only black and white.
// absolute: planes hold gray levels (white 11, black 00), so the band is
// redrawn; otherwise they hold gray masks and the band area is cleared to 00.
void drawSleepBandPlane(const GfxRenderer& renderer, bool absolute);

}  // namespace readingstats
#endif
