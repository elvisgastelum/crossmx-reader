#if CROSSMX_READING_STATS
#include "ClockSetActivity.h"

#include <GfxRenderer.h>
#include <I18n.h>
#include <Logging.h>

#include <cstdio>

#include "CrossPointSettings.h"
#include "MappedInputManager.h"
#include "components/UITheme.h"
#include "readingstats/held/HeldSessions.h"
#include "readingstats/time/ManualClock.h"

namespace fui = freeink::ui;

namespace {
constexpr clockSet::Field TIME_FIELDS[] = {clockSet::Field::HOUR, clockSet::Field::MINUTE};
constexpr clockSet::Field DATE_FIELDS[] = {clockSet::Field::DAY, clockSet::Field::MONTH, clockSet::Field::YEAR};

const char* fieldLabel(const clockSet::Field field) {
  switch (field) {
    case clockSet::Field::HOUR:
      return tr(STR_RS_CLOCK_HOUR);
    case clockSet::Field::MINUTE:
      return tr(STR_RS_CLOCK_MINUTE);
    case clockSet::Field::DAY:
      return tr(STR_RS_CLOCK_DAY);
    case clockSet::Field::MONTH:
      return tr(STR_RS_CLOCK_MONTH);
    case clockSet::Field::YEAR:
      return tr(STR_RS_CLOCK_YEAR);
  }
  return "";
}
}  // namespace

ClockSetActivity::ClockSetActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, const Mode mode,
                                   clockSet::Applied* out)
    : UiListActivity("ClockSet", renderer, mappedInput, true), mode_(mode), out_(out) {}

void ClockSetActivity::onEnter() {
  UiListActivity::onEnter();
  fields_ = clockSet::current();
  for (int i = 0; i < rowCount(); i++) {
    clockSet::Field field;
    rowItems_[i].label = fieldAt(i, field) ? fieldLabel(field) : tr(STR_CONFIRM);
    rowItems_[i].actionValue = static_cast<int16_t>(i);
  }
}

const char* ClockSetActivity::headerTitle() const {
  return mode_ == Mode::TIME ? tr(STR_RS_CLOCK_SET_TIME) : tr(STR_RS_CLOCK_SET_DATE);
}

bool ClockSetActivity::fieldAt(const int index, clockSet::Field& field) const {
  if (index < 0) return false;
  if (mode_ == Mode::TIME) {
    if (index >= 2) return false;
    field = TIME_FIELDS[index];
  } else {
    if (index >= 3) return false;
    field = DATE_FIELDS[index];
  }
  return true;
}

void ClockSetActivity::stepRow(const int index, const int delta) {
  clockSet::Field field;
  if (!fieldAt(index, field)) return;
  clockSet::step(fields_, field, delta);
  requestUpdate();
}

void ClockSetActivity::activateIndex(const int index) {
  nav.selected = index;
  clockSet::Field field;
  if (fieldAt(index, field)) {
    app.clearTapFlash();
    stepRow(index, 1);
    return;
  }
  confirm();
}

void ClockSetActivity::onRowLongPress(const int index) { stepRow(index, -1); }

bool ClockSetActivity::handleCustomInput() {
  clockSet::Field field;
  if (!fieldAt(nav.selected, field)) return false;
  if (mappedInput.wasReleased(MappedInputManager::Button::Left)) {
    stepRow(nav.selected, -1);
    return true;
  }
  if (mappedInput.wasReleased(MappedInputManager::Button::Right)) {
    stepRow(nav.selected, 1);
    return true;
  }
  return false;
}

void ClockSetActivity::confirm() {
  int64_t utc = 0;
  if (!clockSet::toUtc(fields_, utc)) {
    requestUpdate();  // the Confirm row shows Invalid date
    return;
  }
  const auto result = manualClock::set(utc);
  *out_ = clockSet::applied(result, result == manualClock::Set::SET ? heldSessions::count() : 0);
  if (result == manualClock::Set::SET) {
    LOG_INF("CLKSET", "Manual clock set, %u held sessions dated", static_cast<unsigned>(out_->dated));
  } else {
    LOG_ERR("CLKSET", "Manual clock not set, outcome %d", static_cast<int>(result));
  }
  app.clearTapFlash();
  finish();
}

void ClockSetActivity::buildScreen(UiScreen& screen) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  screen.setContentMarginFromScreen(fui::Insets{static_cast<int16_t>(metrics.topPadding + metrics.headerHeight), 0,
                                                static_cast<int16_t>(metrics.buttonHintsHeight), 0});
  screen.spacer(static_cast<int16_t>(metrics.verticalSpacing));

  // Values go into member buffers, so the render pass allocates nothing.
  for (int i = 0; i < rowCount(); i++) {
    clockSet::Field field;
    char* value = values_[i];
    constexpr size_t size = sizeof(values_[0]);
    rowItems_[i].value = value;
    if (!fieldAt(i, field)) {
      const bool invalid = !clockSet::validDate(fields_.year, fields_.month, fields_.day);
      rowItems_[i].value = invalid ? tr(STR_RS_CLOCK_INVALID_DATE) : nullptr;
      continue;
    }
    switch (field) {
      case clockSet::Field::HOUR:
        if (SETTINGS.clockFormat == 1) {
          const int hour12 = fields_.hour % 12 == 0 ? 12 : fields_.hour % 12;
          snprintf(value, size, "%d %s", hour12, fields_.hour < 12 ? tr(STR_RS_CLOCK_AM) : tr(STR_RS_CLOCK_PM));
        } else {
          snprintf(value, size, "%02d", fields_.hour);
        }
        break;
      case clockSet::Field::MINUTE:
        snprintf(value, size, "%02d", fields_.minute);
        break;
      case clockSet::Field::DAY:
        snprintf(value, size, "%d", fields_.day);
        break;
      case clockSet::Field::MONTH:
        snprintf(value, size, "%02d", fields_.month);  // no shared month-name helper to reuse
        break;
      case clockSet::Field::YEAR:
        snprintf(value, size, "%d", fields_.year);
        break;
    }
  }

  fui::ListProps props;
  props.items = rowItems_;
  props.count = static_cast<uint16_t>(rowCount());
  props.action = ACTION_ROW;
  props.inputMask = fui::InputTouch | fui::InputLongPress;  // physical buttons stay in loop()
  props.valueInset = 8;
  props.labelText = screen.theme().smallText;
  props.labelText.maxLines = 1;
  syncListViewport(screen, props);
  screen.list(props);
}
#endif
