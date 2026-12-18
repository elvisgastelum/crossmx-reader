#if CROSSMX_READING_STATS
#include "BookStatsActivity.h"

#include <GfxRenderer.h>
#include <I18n.h>
#include <Memory.h>

#include "MappedInputManager.h"

std::unique_ptr<Activity> BookStatsActivity::create(GfxRenderer& renderer, MappedInputManager& mappedInput) {
  return makeUniqueNoThrow<BookStatsActivity>(renderer, mappedInput);
}

void BookStatsActivity::onEnter() {
  Activity::onEnter();
  // Empty state until RST-25 adds the content.
  view.setStateMessage(tr(STR_RS_NO_SESSIONS));
  requestUpdate();
}

void BookStatsActivity::loop() {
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

void BookStatsActivity::render(RenderLock&&) { view.render(renderer, mappedInput, tr(STR_RS_BOOK_STATS)); }
#endif
