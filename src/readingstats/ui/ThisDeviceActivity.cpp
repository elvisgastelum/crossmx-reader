#if CROSSMX_READING_STATS
#include "ThisDeviceActivity.h"

#include <GfxRenderer.h>
#include <HalClock.h>
#include <I18n.h>
#include <Memory.h>

#include "MappedInputManager.h"
#include "readingstats/LocalStats.h"
#include "sync/ReadingSessionLog.h"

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
  const bool loaded = summary && localStats::load(*summary);
  {
    RenderLock lock;
    view.clear();
    if (updated && !summary) {
      view.setStateMessage(tr(STR_MEMORY_ERROR));
    } else if (!loaded) {
      view.setStateMessage(tr(STR_FILE_OPEN_FAILED));
    } else {
      readingstats::fillThisDevice(view, *summary, halClock.isAvailable(),
                                   StatsMath::today(halClock.isAvailable(), readingSessionLog::clockNow()), content);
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
