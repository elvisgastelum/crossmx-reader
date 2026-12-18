#pragma once

#if CROSSMX_READING_STATS
#include "SleepOptionRow.h"
#include "activities/UiListActivity.h"

// Reading Statistics menu opened from Home. Lists the stats screens and the
// sleep-screen option; Back returns to Home.
class ReadingStatsMenuActivity final : public UiListActivity {
 public:
  ReadingStatsMenuActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
      : UiListActivity("ReadingStatsMenu", renderer, mappedInput) {}

 private:
  enum Row : int { ThisDevice, AllDevices, Rhythm, FinishedBooks, Sleep, RowCount };

  freeink::ui::ListItem rows[RowCount]{};
  readingstats::SleepOptionRow sleepRow;

  // False when activating the row would do nothing (no clock, no sleep option yet).
  bool rowWorks(int index) const;

  int listCount() const override { return RowCount; }
  const char* headerTitle() const override { return tr(STR_RS_MENU_TITLE); }
  void buildScreen(UiScreen& screen) override;
  void activateIndex(int index) override;
  void onBackButton() override { onGoHome(HomeMenuItem::READING_STATS); }
  bool handleCustomInput() override;
  void drawFooter() override;
  void render(RenderLock&&) override;
};
#endif
