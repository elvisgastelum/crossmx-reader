#pragma once

#if CROSSMX_READING_STATS
#include <memory>

#include "PagedStatsView.h"
#include "activities/Activity.h"

// Reading stats merged across synced devices. Shell for now; RST-24 fills it.
class AllDevicesActivity final : public Activity {
 public:
  // nullptr when out of memory.
  static std::unique_ptr<Activity> create(GfxRenderer& renderer, MappedInputManager& mappedInput);

  AllDevicesActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
      : Activity("RsAllDevices", renderer, mappedInput) {}

  void onEnter() override;
  void loop() override;
  void render(RenderLock&&) override;

 private:
  readingstats::PagedStatsView view;
};
#endif
