#if CROSSMX_READING_STATS
#include "ReadingStatsMenuActivity.h"

#include <GfxRenderer.h>
#include <HalClock.h>
#include <I18n.h>
#include <Logging.h>

#include <memory>
#include <utility>

#include "AllDevicesActivity.h"
#include "FinishedBooksActivity.h"
#include "MappedInputManager.h"
#include "RhythmActivity.h"
#include "ThisDeviceActivity.h"
#include "components/UITheme.h"

namespace fui = freeink::ui;

ReadingStatsMenuActivity::MenuRow ReadingStatsMenuActivity::rowAt(const int position) {
  return readingstats::menuRowAt(position, halClock.isAvailable());
}

int ReadingStatsMenuActivity::listCount() const { return readingstats::menuRowCount(halClock.isAvailable()); }

bool ReadingStatsMenuActivity::rowWorks(const int position) const {
  const MenuRow row = rowAt(position);
  if (row == MenuRow::Count) return false;
  if (row == MenuRow::Sleep) return sleepRow.canActivate();
  return true;
}

void ReadingStatsMenuActivity::activateIndex(const int index) {
  if (!rowWorks(index)) return;
  const MenuRow row = rowAt(index);
  app.clearTapFlash();
  nav.selected = index;
  if (row == MenuRow::Sleep) {
    sleepRow.activate();
    requestUpdate();
    return;
  }
  std::unique_ptr<Activity> child;
  switch (row) {
    case MenuRow::ThisDevice:
      child = ThisDeviceActivity::create(renderer, mappedInput);
      break;
    case MenuRow::AllDevices:
      child = AllDevicesActivity::create(renderer, mappedInput);
      break;
    case MenuRow::Rhythm:
      child = RhythmActivity::create(renderer, mappedInput);
      break;
    case MenuRow::FinishedBooks:
      child = FinishedBooksActivity::create(renderer, mappedInput);
      break;
    default:
      return;
  }
  if (child) {
    startActivityForResult(std::move(child), nullptr);
  } else {
    LOG_ERR("RSMENU", "OOM: stats screen");
  }
}

bool ReadingStatsMenuActivity::handleCustomInput() {
  if (sleepRow.handleInput(mappedInput)) {
    requestUpdate();
    return true;
  }
  return false;
}

void ReadingStatsMenuActivity::render(RenderLock&& lock) {
  if (sleepRow.render(renderer, mappedInput)) return;
  UiListActivity::render(std::move(lock));
}

void ReadingStatsMenuActivity::drawFooter() {
  const auto labels = mappedInput.mapLabels(tr(STR_BACK), rowWorks(nav.selected) ? tr(STR_SELECT) : "", tr(STR_DIR_UP),
                                            tr(STR_DIR_DOWN));
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
}

void ReadingStatsMenuActivity::buildScreen(UiScreen& screen) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  screen.setContentMarginFromScreen(fui::Insets{static_cast<int16_t>(metrics.topPadding + metrics.headerHeight), 0,
                                                static_cast<int16_t>(metrics.buttonHintsHeight), 0});
  screen.spacer(static_cast<int16_t>(metrics.verticalSpacing));

  const int count = listCount();
  for (int i = 0; i < count; ++i) {
    fui::ListItem& item = rows[i];
    item = fui::ListItem{};
    switch (rowAt(i)) {
      case MenuRow::ThisDevice:
        item.label = tr(STR_RS_SCOPE_THIS_DEVICE);
        break;
      case MenuRow::AllDevices:
        item.label = tr(STR_RS_SCOPE_ALL_DEVICES);
        break;
      case MenuRow::Rhythm:
        item.label = tr(STR_RS_RHYTHM);
        break;
      case MenuRow::FinishedBooks:
        item.label = tr(STR_RS_FINISHED_BOOKS);
        break;
      default:
        item.label = sleepRow.label();
        item.value = sleepRow.value();
        break;
    }
    item.actionValue = static_cast<int16_t>(i);
  }

  // Row heights come from the theme, not the design preview.
  fui::ListProps props;
  props.items = rows;
  props.count = count;
  props.action = ACTION_ROW;
  props.inputMask = fui::InputTouch;
  syncListViewport(screen, props);
  screen.list(props);
}
#endif
