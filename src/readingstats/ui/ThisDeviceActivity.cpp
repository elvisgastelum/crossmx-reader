#if CROSSMX_READING_STATS
#include "ThisDeviceActivity.h"

#include <GfxRenderer.h>
#include <HalClock.h>
#include <I18n.h>
#include <Memory.h>

#include <algorithm>
#include <ctime>

#include "MappedInputManager.h"
#include "sync/ReadingSessionLog.h"

namespace {

// Today as a StatsMath day, from the clock that stamps new sessions and with
// the same UTC offset rule (ReadingSessionLog.cpp utcOffsetMinutes), so today
// matches the days of the logged sessions. NO_DAY without a clock chip.
int32_t currentDay() {
  if (!halClock.isAvailable()) return StatsMath::NO_DAY;
  const time_t now = static_cast<time_t>(readingSessionLog::clockNow());
  struct tm local;
  struct tm utc;
  localtime_r(&now, &local);
  gmtime_r(&now, &utc);
  utc.tm_isdst = local.tm_isdst;
  const int offsetMinutes = std::clamp(static_cast<int>((now - mktime(&utc)) / 60), -720, 840);
  return StatsMath::localDay(static_cast<int64_t>(now), static_cast<int16_t>(offsetMinutes));
}

}  // namespace

std::unique_ptr<Activity> ThisDeviceActivity::create(GfxRenderer& renderer, MappedInputManager& mappedInput) {
  return makeUniqueNoThrow<ThisDeviceActivity>(renderer, mappedInput);
}

void ThisDeviceActivity::onEnter() {
  Activity::onEnter();
  // update() frees its own work memory before the Summary is allocated.
  const bool updated = StatsCache::update() != StatsCache::UpdateResult::FAILED;
  // Summary is about 4.5 KB: on the heap, freed before the screen shows.
  std::unique_ptr<StatsCache::Summary> summary;
  if (updated) summary = makeUniqueNoThrow<StatsCache::Summary>();
  const bool loaded = summary && StatsCache::load(*summary);
  {
    RenderLock lock;
    view.clear();
    if (updated && !summary) {
      view.setStateMessage(tr(STR_MEMORY_ERROR));
    } else if (!loaded) {
      view.setStateMessage(tr(STR_FILE_OPEN_FAILED));
    } else {
      readingstats::fillThisDevice(view, *summary, halClock.isAvailable(), currentDay(), content);
    }
  }
  requestUpdate();
}

void ThisDeviceActivity::loop() {
  if (mappedInput.wasReleased(MappedInputManager::Button::Back)) {
    finish();
    return;
  }
  bool changed;
  {
    RenderLock lock;
    changed = view.handleInput(mappedInput);
  }
  if (changed) requestUpdate();
}

void ThisDeviceActivity::render(RenderLock&&) { view.render(renderer, mappedInput, tr(STR_RS_THIS_DEVICE)); }
#endif
