#pragma once

#if CROSSMX_READING_STATS
#include <cstdint>
#include <memory>

#include "PagedStatsView.h"
#include "RhythmModel.h"
#include "activities/Activity.h"

// Reading Rhythm: when the user reads, by time of day and day of week, from the
// summed StatsSource figures. All content is PagedStatsView items; the 12-week
// grid is not here (HeatMap draws it).
// Needs a known time (trusted or estimated): never synced, the screen shows only
// the never-synced note. While the time is estimated, a note says so.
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
  // Fills the view from the cache, or sets the state message.
  void load();
  // Builds the content from screen days and their bucket shares. Call under RenderLock.
  void build(const StatsMath::ScreenDays& days, int32_t today,
             const uint8_t (&shares)[readingstats::RhythmModel::kBuckets], const char* dateNote);

  readingstats::PagedStatsView view;
  uint32_t dowMinutes_[7] = {};
  const char* dowLabels_[7] = {};
  readingstats::BarChartData dowChart_;
  char shareText_[96] = {};
};
#endif
