#pragma once

#if CROSSMX_READING_STATS
#include <cstdint>
#include <memory>

#include "PagedStatsView.h"
#include "RhythmModel.h"
#include "activities/Activity.h"

// Reading Rhythm: when and on which days the user reads, from the stats cache.
// Time of Day and Day of Week are PagedStatsView pages. The Last 12 Weeks grid
// does not fit PagedStatsView or BarChart, so this activity draws it on the last
// page; a placeholder item taller than any page reserves that page in the view.
// Needs a known time (trusted or estimated): never synced, the screen shows only
// the never-synced note. While the time is estimated, a note says so.
// With the summary in the server cache it shows this device plus every other
// device (StatsSource); a line at the top states the scope.
class RhythmActivity final : public Activity {
 public:
  // nullptr when out of memory.
  static std::unique_ptr<Activity> create(GfxRenderer& renderer, MappedInputManager& mappedInput);

  RhythmActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
      : Activity("RsRhythm", renderer, mappedInput) {}

  void onEnter() override;
  void loop() override;
  void render(RenderLock&&) override;

 private:
  // Fills the view and the grid from the cache, or sets the state message.
  void load();
  // Builds the content from screen days and their bucket shares. Call under RenderLock.
  void build(const StatsMath::ScreenDays& days, int32_t today,
             const uint8_t (&shares)[readingstats::RhythmModel::kBuckets], const char* dateNote);
  void renderGridPage();

  readingstats::PagedStatsView view;
  uint32_t dowMinutes_[7] = {};
  const char* dowLabels_[7] = {};
  readingstats::BarChartData dowChart_;
  readingstats::BarChartData gridPlaceholder_;  // count 0: draws nothing
  uint8_t calendar_[StatsMath::CALENDAR_DAYS] = {};
  int8_t todayCell_ = -1;
  char shareText_[96] = {};
  char streakText_[64] = {};
  const char* scopeText_ = nullptr;  // tr() text
  char readingDaysValue_[12] = {};   // empty: no Reading Days line
  bool hasGrid_ = false;             // content loaded, so the view's last page is the grid
  bool laidOut_ = false;             // the view has rendered once, so its page count is known
};
#endif
