#pragma once

#if CROSSMX_READING_STATS
#include <memory>

#include "ReadingStatsMenuRows.h"
#include "ReadingStatsMenuView.h"
#include "activities/UiListActivity.h"

// The statistics hub opened from Home: today, the 7-day average, the streak, the 12-week heat map, the
// all-time line and one row per stats screen. The figures are this reader's plus every other reader's
// cached snapshot (StatsSource); it never uses the network. Back returns to Home. The sleep-screen
// stats styles live in Display > Sleep Screen.
class ReadingStatsMenuActivity final : public UiListActivity {
 public:
  ReadingStatsMenuActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
      : UiListActivity("ReadingStatsMenu", renderer, mappedInput) {}

  void onEnter() override;

 private:
  using MenuRow = readingstats::MenuRow;

  freeink::ui::ListItem rows[static_cast<int>(MenuRow::Count)]{};
  std::unique_ptr<readingstats::HubFigures> figures;  // nullptr while loading, or when message is an error
  const char* message = nullptr;                      // tr() text shown without figures
  readingstats::HubLayout layout;                     // of the frame being drawn; render task only

  // Reads the statistics from the SD card and replaces the figures. Every other block is freed on return.
  void load();

  int listCount() const override;
  void drawChrome() override;
  void buildScreen(UiScreen& screen) override;
  void activateIndex(int index) override;
  void onBackButton() override { onGoHome(HomeMenuItem::READING_STATS); }
  void drawFooter() override;
};
#endif
