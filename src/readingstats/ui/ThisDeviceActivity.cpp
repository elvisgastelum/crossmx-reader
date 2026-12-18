#if CROSSMX_READING_STATS
#include "ThisDeviceActivity.h"

#include <GfxRenderer.h>
#include <I18n.h>
#include <Memory.h>

#include "MappedInputManager.h"

std::unique_ptr<Activity> ThisDeviceActivity::create(GfxRenderer& renderer, MappedInputManager& mappedInput) {
  return makeUniqueNoThrow<ThisDeviceActivity>(renderer, mappedInput);
}

void ThisDeviceActivity::onEnter() {
  Activity::onEnter();
  // Empty state until RST-23 adds the content.
  view.setStateMessage(tr(STR_RS_NO_SESSIONS));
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
