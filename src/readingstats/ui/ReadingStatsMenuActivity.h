#pragma once

#if CROSSMX_READING_STATS
#include <atomic>
#include <memory>

#include "ReadingStatsMenuFocus.h"
#include "ReadingStatsMenuView.h"
#include "activities/UiListActivity.h"

// The statistics hub opened from Home: today, the 7-day average, the streak, the 12-week heat map, the
// all-time line and one row per stats screen. The figures are this reader's plus every other reader's
// cached snapshot (StatsSource). The sync icon in the header corner runs the manual sync, the only use of the
// network here, and Back cancels it. Back otherwise returns to Home. The sleep-screen stats styles live in
// Display > Sleep Screen.
class ReadingStatsMenuActivity final : public UiListActivity {
 public:
  ReadingStatsMenuActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
      : UiListActivity("ReadingStatsMenu", renderer, mappedInput) {}

  void onEnter() override;

 private:
  using MenuRow = readingstats::MenuRow;

  static constexpr freeink::ui::ActionId ACTION_SYNC = ACTION_USER;

  freeink::ui::ListItem rows[static_cast<int>(MenuRow::Count)]{};
  std::unique_ptr<readingstats::HubFigures> figures;  // nullptr while loading, or when message is an error
  const char* message = nullptr;                      // tr() text shown without figures
  readingstats::HubLayout layout;                     // of the frame being drawn; render task only
  std::atomic<bool> iconFocused{false};
  bool syncing = false;       // a sync blocks the loop task
  bool account = false;       // as of the last load()
  bool iconSelected = false;  // by touch; loop() acts on it after the touch routing

  // Reads the statistics from the SD card and replaces the figures. Every other block is freed on return.
  // sync: what the hub says about the last sync.
  void load(StatsPull::State sync);
  readingstats::HubState state() const;
  void press(readingstats::HubKey key);
  void selectIcon(readingstats::HubAction action);
  void sync();
  void openSyncSettings();
  void buildHeader(UiScreen& screen);

  int listCount() const override;
  void drawChrome() override;
  void buildScreen(UiScreen& screen) override;
  void activateIndex(int index) override;
  bool handleCustomInput() override;
  bool handleButtons() override;
  void navigateButtons() override;
  void drawFooter() override;
};
#endif
