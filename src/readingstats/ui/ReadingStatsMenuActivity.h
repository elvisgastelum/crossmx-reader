#pragma once

#if CROSSMX_READING_STATS
#include "ReadingStatsMenuRows.h"
#include "SleepOptionRow.h"
#include "activities/UiListActivity.h"

// Reading Statistics menu opened from Home. Lists the stats screens and the
// sleep-screen option; Back returns to Home.
class ReadingStatsMenuActivity final : public UiListActivity {
 public:
  ReadingStatsMenuActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
      : UiListActivity("ReadingStatsMenu", renderer, mappedInput) {}

 private:
  using MenuRow = readingstats::MenuRow;

  freeink::ui::ListItem rows[static_cast<int>(MenuRow::Count)]{};
  readingstats::SleepOptionRow sleepRow;

  // The row at a list position; Rhythm is left out without a clock chip.
  static MenuRow rowAt(int position);
  // False when activating the row would do nothing (no sleep option yet).
  bool rowWorks(int position) const;

  int listCount() const override;
  const char* headerTitle() const override { return tr(STR_RS_MENU_TITLE); }
  void buildScreen(UiScreen& screen) override;
  void activateIndex(int index) override;
  void onBackButton() override { onGoHome(HomeMenuItem::READING_STATS); }
  bool handleCustomInput() override;
  void drawFooter() override;
  void render(RenderLock&&) override;
};
#endif
