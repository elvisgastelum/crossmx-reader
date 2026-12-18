#pragma once

#if CROSSMX_READING_STATS
#include "activities/Activity.h"

// Reading Statistics menu opened from Home. Shows the title and Back only;
// the stats screens are added to it later.
class ReadingStatsMenuActivity final : public Activity {
 public:
  ReadingStatsMenuActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
      : Activity("ReadingStatsMenu", renderer, mappedInput) {}

  void onEnter() override;
  void loop() override;
  void render(RenderLock&&) override;
};
#endif
