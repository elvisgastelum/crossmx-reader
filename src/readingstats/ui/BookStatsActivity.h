#pragma once

#if CROSSMX_READING_STATS
#include <memory>

#include "PagedStatsView.h"
#include "activities/Activity.h"

// Stats for one finished book. Shell for now; RST-25 fills it and opens it from Finished Books.
class BookStatsActivity final : public Activity {
 public:
  // nullptr when out of memory.
  static std::unique_ptr<Activity> create(GfxRenderer& renderer, MappedInputManager& mappedInput);

  BookStatsActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
      : Activity("RsBookStats", renderer, mappedInput) {}

  void onEnter() override;
  void loop() override;
  void render(RenderLock&&) override;

 private:
  readingstats::PagedStatsView view;
};
#endif
