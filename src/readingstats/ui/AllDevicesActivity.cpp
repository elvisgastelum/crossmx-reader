#if CROSSMX_READING_STATS
#include "AllDevicesActivity.h"

#include <GfxRenderer.h>
#include <I18n.h>
#include <Memory.h>

#include "MappedInputManager.h"

std::unique_ptr<Activity> AllDevicesActivity::create(GfxRenderer& renderer, MappedInputManager& mappedInput) {
  return makeUniqueNoThrow<AllDevicesActivity>(renderer, mappedInput);
}

void AllDevicesActivity::onEnter() {
  Activity::onEnter();
  // Empty state until RST-24 adds the content.
  view.setStateMessage(tr(STR_RS_NO_SESSIONS));
  requestUpdate();
}

void AllDevicesActivity::loop() {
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

void AllDevicesActivity::render(RenderLock&&) { view.render(renderer, mappedInput, tr(STR_RS_ALL_DEVICES)); }
#endif
