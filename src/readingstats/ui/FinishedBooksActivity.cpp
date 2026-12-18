#if CROSSMX_READING_STATS
#include "FinishedBooksActivity.h"

#include <GfxRenderer.h>
#include <I18n.h>
#include <Memory.h>

#include "MappedInputManager.h"

std::unique_ptr<Activity> FinishedBooksActivity::create(GfxRenderer& renderer, MappedInputManager& mappedInput) {
  return makeUniqueNoThrow<FinishedBooksActivity>(renderer, mappedInput);
}

void FinishedBooksActivity::onEnter() {
  Activity::onEnter();
  // Empty state until RST-25 adds the content.
  view.setStateMessage(tr(STR_RS_NO_FINISHED));
  requestUpdate();
}

void FinishedBooksActivity::loop() {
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

void FinishedBooksActivity::render(RenderLock&&) { view.render(renderer, mappedInput, tr(STR_RS_FINISHED_BOOKS)); }
#endif
