#pragma once

#if CROSSMX_READING_STATS
#include <memory>

#include "PagedStatsView.h"
#include "activities/Activity.h"

// Reading stats for this device. Shell for now; RST-23 fills it.
class ThisDeviceActivity final : public Activity {
 public:
  // nullptr when out of memory.
  static std::unique_ptr<Activity> create(GfxRenderer& renderer, MappedInputManager& mappedInput);

  ThisDeviceActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
      : Activity("RsThisDevice", renderer, mappedInput) {}

  void onEnter() override;
  void loop() override;
  void render(RenderLock&&) override;

 private:
  readingstats::PagedStatsView view;
};
#endif
