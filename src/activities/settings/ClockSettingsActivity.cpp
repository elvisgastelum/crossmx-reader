#include "ClockSettingsActivity.h"

#include <GfxRenderer.h>
#include <HalClock.h>
#include <I18n.h>
#include <Logging.h>
#include <Memory.h>

#include <memory>

#include "ClockSyncActivity.h"
#include "CrossPointSettings.h"
#include "MappedInputManager.h"
#include "TimezonePickerActivity.h"
#include "components/UITheme.h"
#include "util/Timezones.h"
#if CROSSMX_READING_STATS  // crossmx: reading-stats
#include <cstdio>

#include "readingstats/ClockDisplay.h"
#include "readingstats/ui/ClockSetActivity.h"
#include "readingstats/ui/ClockSetModel.h"
#if FREEINK_DEVICE_X4
#include <algorithm>

#include "readingstats/power/ClockLog.h"
#include "readingstats/time/ClockPolicy.h"
#endif
#endif

namespace fui = freeink::ui;

namespace {
enum MenuItem {
  ITEM_TIMEZONE = 0,
  ITEM_DST,
  ITEM_FORMAT,
  ITEM_SHOW_ON_HOME,
  ITEM_SYNC,
#if CROSSMX_READING_STATS  // crossmx: reading-stats
  ITEM_SET_TIME,
  ITEM_SET_DATE,
#if FREEINK_DEVICE_X4
  ITEM_KEEP_CLOCK,
#endif
#endif
};

// clang-format off
const StrId menuNames[ClockSettingsActivity::ITEM_COUNT] = {
    StrId::STR_TIMEZONE,        StrId::STR_CLOCK_DST,      StrId::STR_CLOCK_FORMAT,
    StrId::STR_CLOCK_IN_HEADER, StrId::STR_CLOCK_SYNC_NOW,
#if CROSSMX_READING_STATS  // crossmx: reading-stats
    StrId::STR_RS_CLOCK_SET_TIME, StrId::STR_RS_CLOCK_SET_DATE,
#if FREEINK_DEVICE_X4
    StrId::STR_RS_KEEP_CLOCK,
#endif
#endif
};
// clang-format on

const StrId dstNames[CrossPointSettings::CLOCK_DST_MODE_COUNT] = {StrId::STR_CLOCK_DST_AUTO, StrId::STR_STATE_ON,
                                                                  StrId::STR_STATE_OFF};
}  // namespace

ClockSettingsActivity::ClockSettingsActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
    : UiListActivity("ClockSettings", renderer, mappedInput) {}

void ClockSettingsActivity::onEnter() {
  UiListActivity::onEnter();
  for (int i = 0; i < ITEM_COUNT; i++) {
    rowItems_[i].label = I18N.get(menuNames[i]);
    rowItems_[i].actionValue = static_cast<int16_t>(i);
  }
#if CROSSMX_READING_STATS  // crossmx: reading-stats
  refreshCheckNote();
#if FREEINK_DEVICE_X4
  keepClockOffered_ = clockPolicy::offered(clockPolicy::board());
  loadUsage();
#endif
#endif
}

const char* ClockSettingsActivity::headerTitle() const { return tr(STR_CLOCK); }

void ClockSettingsActivity::activateIndex(const int index) {
  nav.selected = index;
  app.clearTapFlash();
  switch (index) {
    case ITEM_TIMEZONE:
      if (auto activity = makeUniqueNoThrow<TimezonePickerActivity>(renderer, mappedInput)) {
        startActivityForResult(std::move(activity), nullptr);
      } else {
        LOG_ERR("CLKSET", "OOM: TimezonePickerActivity");
      }
      return;
    case ITEM_DST:
      SETTINGS.clockDst = (SETTINGS.clockDst + 1) % CrossPointSettings::CLOCK_DST_MODE_COUNT;
      timezones::applyToClock();
      break;
    case ITEM_FORMAT:
      SETTINGS.clockFormat = (SETTINGS.clockFormat + 1) % 2;
      break;
    case ITEM_SHOW_ON_HOME:
      SETTINGS.clockShowInHeader = (SETTINGS.clockShowInHeader + 1) % 2;
      break;
    case ITEM_SYNC:
      if (auto activity = makeUniqueNoThrow<ClockSyncActivity>(renderer, mappedInput)) {
#if CROSSMX_READING_STATS  // crossmx: reading-stats
        // A sync may finish a manual-time check: the note then shows its result.
        applied_ = {};
        startActivityForResult(std::move(activity), [this](const ActivityResult&) {
          refreshCheckNote();
#if FREEINK_DEVICE_X4
          loadUsage();
#endif
          requestUpdate();
        });
#else
        startActivityForResult(std::move(activity), nullptr);
#endif
      } else {
        LOG_ERR("CLKSET", "OOM: ClockSyncActivity");
      }
      return;
#if CROSSMX_READING_STATS  // crossmx: reading-stats
    case ITEM_SET_TIME:
    case ITEM_SET_DATE: {
      applied_ = {};
      const auto mode = index == ITEM_SET_TIME ? ClockSetActivity::Mode::TIME : ClockSetActivity::Mode::DATE;
      if (auto activity = makeUniqueNoThrow<ClockSetActivity>(renderer, mappedInput, mode, &applied_)) {
        startActivityForResult(std::move(activity), [this](const ActivityResult&) {
          refreshCheckNote();
          requestUpdate();
        });
      } else {
        LOG_ERR("CLKSET", "OOM: ClockSetActivity");
      }
      return;
    }
#if FREEINK_DEVICE_X4
    case ITEM_KEEP_CLOCK:
      SETTINGS.keepClockInSleep = SETTINGS.keepClockInSleep ? 0 : 1;
      loadUsage();
      break;
#endif
#endif
    default:
      return;
  }
  SETTINGS.saveToFile();
  requestUpdate();
}

void ClockSettingsActivity::buildScreen(UiScreen& screen) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  screen.setContentMarginFromScreen(fui::Insets{static_cast<int16_t>(metrics.topPadding + metrics.headerHeight), 0,
                                                static_cast<int16_t>(metrics.buttonHintsHeight), 0});
  screen.spacer(static_cast<int16_t>(metrics.verticalSpacing));

  // Every value is a flash/translation string or the member time buffer, so
  // the render pass allocates nothing.
  rowItems_[ITEM_TIMEZONE].value = timezones::table()[timezones::activeIndex()].name;
  const uint8_t dst = SETTINGS.clockDst < CrossPointSettings::CLOCK_DST_MODE_COUNT ? SETTINGS.clockDst : uint8_t{0};
  rowItems_[ITEM_DST].value = I18N.get(dstNames[dst]);
  rowItems_[ITEM_FORMAT].value = SETTINGS.clockFormat == 1 ? tr(STR_CLOCK_FORMAT_12H) : tr(STR_CLOCK_FORMAT_24H);
  GUI.setCheckboxRow(rowItems_[ITEM_SHOW_ON_HOME], SETTINGS.clockShowInHeader);
  // The sync row's value is the current time itself: it confirms the sync,
  // previews format/zone changes, and reads "Not Set" until the first sync.
#if CROSSMX_READING_STATS  // crossmx: reading-stats
  // The time the clock shows (clockDisplay, manual offset applied), or "Not Set".
  const bool timeShown =
      clockSet::syncRowTime(syncTime_, sizeof(syncTime_), SETTINGS.clockFormat == 1, SETTINGS.clockHasBeenSynced);
  rowItems_[ITEM_SYNC].value = timeShown ? syncTime_ : tr(STR_NOT_SET);
#if FREEINK_DEVICE_X4
  GUI.setCheckboxRow(rowItems_[ITEM_KEEP_CLOCK], SETTINGS.keepClockInSleep);
#endif
#else
  rowItems_[ITEM_SYNC].value =
      SETTINGS.clockHasBeenSynced && halClock.formatTime(syncTime_, sizeof(syncTime_), SETTINGS.clockFormat == 1)
          ? syncTime_
          : tr(STR_NOT_SET);
#endif

#if CROSSMX_READING_STATS  // crossmx: reading-stats
  if (note_[0] != '\0') {
    // A band of up to two lines under the list; the list takes the rest.
    fui::TextAreaProps note;
    note.text = note_;
    note.showCaret = false;
    note.style = screen.theme().smallText;
    screen.textArea(note, static_cast<int16_t>(screen.target().lineHeight(note.style.font) * 2),
                    fui::LayoutAnchor::Bottom);
  }
#if FREEINK_DEVICE_X4
  // Formatted here, so a change of zone or format shows at once. Empty without data and with the setting off.
  clockSet::formatUsage(usage_, sizeof(usage_), summary_, SETTINGS.clockFormat == 1);
  if (usage_[0] != '\0') {
    // Above the note: the last sync and the last sleep, wrapped to at most four lines.
    fui::TextAreaProps usage;
    usage.text = usage_;
    usage.showCaret = false;
    usage.style = screen.theme().smallText;
    const uint32_t measured =
        fui::textAreaMeasure(screen.target(), screen.contentRect().width, usage_, usage.style, 0).lineCount;
    const int16_t lines = static_cast<int16_t>(std::min<uint32_t>(measured, 4));
    screen.textArea(usage, static_cast<int16_t>(screen.target().lineHeight(usage.style.font) * lines),
                    fui::LayoutAnchor::Bottom);
  }
#endif
#endif

  fui::ListProps props;
  props.items = rowItems_;
  props.count = listCount();
  props.action = ACTION_ROW;
  props.inputMask = fui::InputTouch;  // physical buttons stay in loop()
  props.valueInset = 8;
  props.labelText = screen.theme().smallText;
  props.labelText.maxLines = 2;
  syncListViewport(screen, props);
  screen.list(props);
}

#if CROSSMX_READING_STATS  // crossmx: reading-stats
void ClockSettingsActivity::refreshCheckNote() {
  manualClock::CheckResult result{};
  const bool hasResult = manualClock::lastCheck(result);
  clockSet::formatNote(note_, sizeof(note_), applied_, hasResult, result);
}

#if FREEINK_DEVICE_X4
void ClockSettingsActivity::loadUsage() {
  driftLog::Summary summary;
  if (keepClockOffered_ && SETTINGS.keepClockInSleep) clockLog::summary(summary);
  RenderLock lock(*this);
  summary_ = summary;
}
#endif
#endif
