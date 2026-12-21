#pragma once
#include "activities/UiListActivity.h"
#if CROSSMX_READING_STATS  // crossmx: reading-stats
#include "readingstats/ClockDisplay.h"
#include "readingstats/ui/ClockSetModel.h"
#endif

// Clock configuration under System settings: timezone, 12/24-hour format,
// home-header display, and manual NTP sync. Only reachable when
// halClock.isAvailable() — SettingsActivity gates the entry.
class ClockSettingsActivity final : public UiListActivity {
 public:
  explicit ClockSettingsActivity(GfxRenderer& renderer, MappedInputManager& mappedInput);

#if CROSSMX_READING_STATS               // crossmx: reading-stats
  static constexpr int ITEM_COUNT = 7;  // upstream rows, then Set Time and Set Date (IRS-20)
#else
  static constexpr int ITEM_COUNT = 5;
#endif

  void onEnter() override;

 private:
  int listCount() const override { return ITEM_COUNT; }
  void buildScreen(UiScreen& screen) override;
  void activateIndex(int index) override;
  const char* headerTitle() const override;

  // Row values are flash/translation strings assigned directly into rowItems_;
  // the one formatted value (the sync row's live time) lives here so its
  // pointer stays valid across the frame.
#if CROSSMX_READING_STATS                         // crossmx: reading-stats
  char syncTime_[clockDisplay::TEXT_SIZE] = {0};  // the longest hour text, "~12:00 PM"
#else
  // Fits "HH:MM PM" + NUL.
  char syncTime_[9] = {0};
#endif
  freeink::ui::ListItem rowItems_[ITEM_COUNT]{};
#if CROSSMX_READING_STATS  // crossmx: reading-stats
  // The note line: what the last manual set did, else the last Wi-Fi check. Read on enter and when a set screen
  // returns, never on every render.
  void refreshCheckNote();
  clockSet::Applied applied_{};
  char note_[96] = {0};
#endif
};
