#pragma once

#if CROSSMX_READING_STATS
#include <memory>

#include "PagedStatsView.h"
#include "activities/Activity.h"

// Reading Rhythm: when and on which days the user reads. Shell for now; RST-23 fills it.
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
  readingstats::PagedStatsView view;
};
#endif
