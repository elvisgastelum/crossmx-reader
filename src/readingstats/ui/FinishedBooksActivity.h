#pragma once

#if CROSSMX_READING_STATS
#include <memory>

#include "PagedStatsView.h"
#include "activities/Activity.h"

// List of finished books. Shell for now; RST-25 fills it.
class FinishedBooksActivity final : public Activity {
 public:
  // nullptr when out of memory.
  static std::unique_ptr<Activity> create(GfxRenderer& renderer, MappedInputManager& mappedInput);

  FinishedBooksActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
      : Activity("RsFinishedBooks", renderer, mappedInput) {}

  void onEnter() override;
  void loop() override;
  void render(RenderLock&&) override;

 private:
  readingstats::PagedStatsView view;
};
#endif
