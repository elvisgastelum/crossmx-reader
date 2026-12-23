#if CROSSMX_READING_STATS
#include "TimelineActivity.h"

#include <Arduino.h>
#include <GfxRenderer.h>
#include <HalDisplay.h>
#include <I18n.h>
#include <Logging.h>
#include <Memory.h>

#include <algorithm>
#include <utility>

#include "BookStatsActivity.h"
#include "DateNote.h"
#include "MappedInputManager.h"
#include "components/UITheme.h"
#include "readingstats/LocalStats.h"

namespace timeline = readingstats::timeline;

std::unique_ptr<Activity> TimelineActivity::create(GfxRenderer& renderer, MappedInputManager& mappedInput) {
  return makeUniqueNoThrow<TimelineActivity>(renderer, mappedInput);
}

void TimelineActivity::onEnter() {
  Activity::onEnter();
  // The whole session log is read, so show that the screen is working first.
  message = tr(STR_LOADING);
  requestUpdateAndWait();
  load();
  requestUpdate();
}

void TimelineActivity::load() {
  const localStats::Today today = localStats::today();
  const unsigned long started = millis();
  // Before the store, so that their blocks are never held together.
  const int32_t heldFrom = localStats::oldestUndatedDay(localStats::clockNow());
  timeline::Notes found;
  found.date = readingstats::dateNote(today.state);
  if (heldFrom != StatsMath::NO_DAY) found.held = tr(STR_RS_HELD_HIDDEN);
  auto loaded = TimelineStore::load(today.day);
  const char* state = nullptr;
  if (!loaded) {
    LOG_ERR("RSTIME", "Timeline not loaded");
    state = tr(STR_FILE_OPEN_FAILED);
  } else {
    LOG_INF("RSTIME", "%u entries in %lu ms", static_cast<unsigned>(loaded->size()), millis() - started);
    if (loaded->othersCut()) found.readers = tr(STR_RS_CUT_READERS);
    if (loaded->size() == 0) {
      if (!readingstats::datesKnown(today.state)) {
        state = found.date;  // the never-synced note
      } else if (found.held != nullptr) {
        state = found.held;
      } else {
        state = found.readers != nullptr ? found.readers : tr(STR_RS_NO_SESSIONS);
      }
      loaded.reset();
    }
  }

  RenderLock lock;
  message = state;
  notes = found;
  store = std::move(loaded);
  if (store) pager.open(*store, today.day, heldFrom);
}

void TimelineActivity::loop() {
  using Button = MappedInputManager::Button;
  if (mappedInput.wasReleased(Button::Back)) {
    finish();
    return;
  }
  if (!store) return;
  if (mappedInput.wasReleased(Button::Confirm)) {
    openSelected();
    return;
  }
  int x = 0;
  int y = 0;
  if (mappedInput.wasScreenTapped(x, y)) {
    bool onBook;
    {
      RenderLock lock;
      onBook = pager.select(timeline::itemAt(layout, pager, y));
    }
    if (onBook) openSelected();
    return;
  }
  const auto swipe = mappedInput.wasSwipe();
  if (swipe == MappedInputManager::SwipeDir::Up || swipe == MappedInputManager::SwipeDir::Down) {
    move(swipe == MappedInputManager::SwipeDir::Up, true);
    return;
  }
  buttonNavigator.onNextPress([this] { move(true, false); });
  buttonNavigator.onPreviousPress([this] { move(false, false); });
  buttonNavigator.onNextContinuous([this] { move(true, true); });
  buttonNavigator.onPreviousContinuous([this] { move(false, true); });
}

void TimelineActivity::move(const bool older, const bool page) {
  bool changed;
  {
    RenderLock lock;
    changed = page ? pager.flip(older) : pager.step(older);
  }
  if (changed) requestUpdate();
}

void TimelineActivity::openSelected() {
  char document[SessionLogReader::DOC_ID_LENGTH + 1];
  {
    RenderLock lock;
    if (pager.selected() < 0) return;
    store->document(store->entry(pager.item(pager.selected()).entry), document);
  }
  auto child = BookStatsActivity::createForDocument(renderer, mappedInput, document);
  if (child) {
    startActivityForResult(std::move(child), nullptr);
  } else {
    LOG_ERR("RSTIME", "OOM: book stats");
  }
}

void TimelineActivity::render(RenderLock&&) {
  UITheme& theme = UITheme::getInstance();
  const auto& metrics = theme.getMetrics();
  const Rect header = theme.getHeaderRect(renderer, true);
  const Rect safe = theme.getScreenSafeArea(renderer, true);
  const int top = std::max(safe.y, header.y + header.height) + metrics.verticalSpacing;
  const timeline::Area area{safe.x + metrics.contentSidePadding, top, safe.width - 2 * metrics.contentSidePadding,
                            safe.y + safe.height - metrics.verticalSpacing - top};

  renderer.clearScreen();
  char range[timeline::kRangeBytes] = {};
  if (store) {
    layout = timeline::measure(renderer, area, *store, notes);
    pager.layout(layout.heights);
    timeline::formatWeekRange(range, sizeof(range), pager.monday());
  }
  GUI.drawHeader(renderer, header, tr(STR_RS_TIMELINE), store ? range : nullptr);
  if (store) {
    timeline::draw(renderer, layout, pager, *store);
  } else if (message != nullptr) {
    timeline::drawMessage(renderer, area, message);
  }
  const auto labels = mappedInput.mapLabels(tr(STR_BACK), store && pager.selected() >= 0 ? tr(STR_SELECT) : "",
                                            store && pager.canStep(false) ? tr(STR_DIR_UP) : "",
                                            store && pager.canStep(true) ? tr(STR_DIR_DOWN) : "");
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
  renderer.displayBuffer(opened ? HalDisplay::FAST_REFRESH : HalDisplay::HALF_REFRESH);
  opened = true;
}
#endif
