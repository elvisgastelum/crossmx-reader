#pragma once

#if CROSSMX_READING_STATS
#include <memory>

#include "TimelineView.h"
#include "activities/Activity.h"
#include "util/ButtonNavigator.h"

// The reading journal of the last 12 weeks, a week at a time, opened from the statistics hub. Up and Down go from book
// to book and then to the next page; held, or by swipe, they go a page at a time. Select opens Book Stats.
//
// Reads the session log and the server cache once in onEnter. Holds the TimelineStore (at most 6.4 KB) until it closes,
// also under Book Stats; no sync starts from here.
class TimelineActivity final : public Activity {
 public:
  // nullptr when out of memory.
  static std::unique_ptr<Activity> create(GfxRenderer& renderer, MappedInputManager& mappedInput);

  TimelineActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
      : Activity("RsTimeline", renderer, mappedInput) {}

  void onEnter() override;
  void loop() override;
  void render(RenderLock&&) override;

 private:
  // Written under RenderLock.
  std::unique_ptr<TimelineStore> store;  // nullptr: message shows instead
  readingstats::timeline::Pager pager;
  readingstats::timeline::Layout layout;  // of the last render; loop() maps taps with it
  const char* message = nullptr;          // tr() text
  readingstats::timeline::Notes notes;
  bool opened = false;  // first frame drawn

  ButtonNavigator buttonNavigator;

  void load();
  void move(bool older, bool page);
  void openSelected();
};
#endif
