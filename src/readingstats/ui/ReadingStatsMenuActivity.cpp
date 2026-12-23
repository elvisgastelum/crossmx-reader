#if CROSSMX_READING_STATS
#include "ReadingStatsMenuActivity.h"

#include <FreeInkUIIcon.h>
#include <GfxRenderer.h>
#include <HalGPIO.h>
#include <I18n.h>
#include <Logging.h>
#include <Memory.h>

#include <algorithm>
#include <cstring>
#include <utility>

#include "CrossPointSettings.h"
#include "FinishedBooksActivity.h"
#include "FinishedBooksRows.h"
#include "MappedInputManager.h"
#include "ReadingStatsMenuHeader.h"
#include "RhythmActivity.h"
#include "RhythmModel.h"
#include "TimelineActivity.h"
#include "activities/settings/KOReaderSettingsActivity.h"
#include "components/HeaderBackTapTarget.h"
#include "components/UITheme.h"
#include "components/icons/headerIcons.h"
#include "readingstats/HeaderDate.h"
#include "readingstats/LocalStats.h"
#include "readingstats/StatsCache.h"
#include "readingstats/StatsMerge.h"
#include "readingstats/StatsSource.h"
#include "readingstats/TimelineStore.h"
#include "readingstats/sync/BackCancel.h"
#include "readingstats/sync/StatsNetSession.h"
#include "readingstats/sync/StatsPull.h"

namespace fui = freeink::ui;

namespace {

using readingstats::HubAction;
using readingstats::HubKey;

struct FinishedCount {
  int year;  // of today; 0 when unknown
  readingstats::FinishedTotals totals;
};

void countBook(const StatsMerge::MergedBook& book, uint32_t, void* context) {
  auto& count = *static_cast<FinishedCount*>(context);
  ++count.totals.total;
  if (count.year > 0 && readingstats::finished::yearOfDay(book.book.finishDay) == count.year) ++count.totals.thisYear;
}

// The books Finished Books lists. Heap: ServerBooks (about 6.5 KB) and what loadServerBooks needs,
// freed on return; without it the count is this reader's alone.
readingstats::FinishedTotals countFinished(const int year) {
  auto server = makeUniqueNoThrow<StatsMerge::ServerBooks>();
  if (server && !StatsMerge::loadServerBooks(*server)) server.reset();
  FinishedCount count{year, {}};
  if (!StatsMerge::forEachFinished(server.get(), &countBook, &count)) {
    LOG_ERR("RSMENU", "Stats cache books unreadable");
    return {};
  }
  count.totals.known = true;
  return count.totals;
}

// Copies the title of yesterday's first book; false when nothing was read. The store (at most
// TimelineStore::LOAD_PEAK_BYTES) is freed on return: the hub keeps the title alone. Loading it parses
// the whole session log, so it is skipped when the map shows no reading on that day. With a cut
// list of readers the map is this reader's alone, so a book read only on another one is left out.
bool yesterdayTitle(const StatsSource::View& view, const int32_t today, char (&out)[TimelineStore::TITLE_SIZE]) {
  if (!view.hasDays || today == StatsMath::NO_DAY) return false;
  // Never negative: the last week starts at cell 77.
  if (view.days.calendar[readingstats::RhythmModel::calendarToday(today) - 1] == 0) return false;
  const auto store = TimelineStore::load(today);
  if (!store) return false;
  for (size_t i = 0; i < store->size(); ++i) {
    const TimelineStore::Entry& entry = store->entry(i);
    if (entry.day > today - 1) continue;
    if (entry.day < today - 1) return false;
    memcpy(out, store->title(entry), sizeof(out));
    return true;
  }
  return false;
}

}  // namespace

int ReadingStatsMenuActivity::listCount() const { return readingstats::menuRowCount(); }

void ReadingStatsMenuActivity::onEnter() {
  // update() can rebuild the whole cache from SD, so show that the screen is working first.
  message = tr(STR_LOADING);
  UiListActivity::onEnter();
  app.on(
      ACTION_SYNC,
      [](const fui::ActionEvent&, void* self) {
        auto* const hub = static_cast<ReadingStatsMenuActivity*>(self);
        hub->app.clearTapFlash();
        hub->iconSelected = true;
      },
      this);
  requestUpdateAndWait();
  load(StatsPull::state());
  requestUpdate();
}

void ReadingStatsMenuActivity::load(const StatsPull::State sync) {
  const char* error = nullptr;
  const localStats::Today now = localStats::today();
  // About 0.8 KB, kept while the hub is open; nothing of it fits the task stack.
  auto next = makeUniqueNoThrow<readingstats::HubFigures>();
  auto view = makeUniqueNoThrow<StatsSource::View>();

  // update() frees its own work memory before the Summary is allocated.
  if (!next || !view) {
    error = tr(STR_MEMORY_ERROR);
  } else if (StatsCache::update() == StatsCache::UpdateResult::FAILED) {
    error = tr(STR_FILE_OPEN_FAILED);
  } else {
    // About 4.5 KB, freed before the books and the timeline are read.
    const auto summary = makeUniqueNoThrow<StatsCache::Summary>();
    if (!summary) {
      error = tr(STR_MEMORY_ERROR);
    } else if (!localStats::load(*summary)) {
      error = tr(STR_FILE_OPEN_FAILED);
    } else {
      StatsSource::load(*summary, now.day, *view);
    }
  }

  if (error == nullptr) {
    char title[TimelineStore::TITLE_SIZE];
    readingstats::HubData data{*view, now};
    data.sync = sync;
    StatsPull::Info info;
    if (StatsPull::loadInfo(info)) data.syncedAt = info.syncedAt;
    data.twelveHour = SETTINGS.clockFormat == 1;
    data.finished = countFinished(readingstats::finished::yearOfDay(now.day));
    if (yesterdayTitle(*view, now.day, title)) data.yesterdayTitle = title;
    readingstats::fillHubFigures(*next, data);
  } else {
    LOG_ERR("RSMENU", "Statistics not loaded");
    next.reset();
  }

  RenderLock lock;
  figures = std::move(next);
  message = error;
  account = sync != StatsPull::State::NOT_SET_UP;
  syncing = false;
}

readingstats::HubState ReadingStatsMenuActivity::state() const {
  return {.onIcon = iconFocused, .row = nav.selected, .syncing = syncing, .account = account};
}

void ReadingStatsMenuActivity::press(const HubKey key) {
  const readingstats::HubPress result = readingstats::pressHubKey(state(), key);
  switch (result.action) {
    case HubAction::Focus:
      iconFocused = result.onIcon;
      moveSelectionTo(result.row);
      return;
    case HubAction::OpenRow:
      activateIndex(result.row);
      return;
    case HubAction::Sync:
    case HubAction::OpenSyncSettings:
      selectIcon(result.action);
      return;
    case HubAction::Leave:
      onGoHome(HomeMenuItem::READING_STATS);
      return;
    case HubAction::Cancel:  // BackCancel reads the button: loop() does not run during a sync
    case HubAction::None:
      return;
  }
}

void ReadingStatsMenuActivity::selectIcon(const HubAction action) {
  if (action == HubAction::Sync) sync();
  if (action == HubAction::OpenSyncSettings) openSyncSettings();
}

void ReadingStatsMenuActivity::sync() {
  {
    RenderLock lock;
    syncing = true;
  }
  // The busy icon must reach the panel before the framebuffer is lent.
  requestUpdateAndWait();
  BackCancel back(mappedInput);
  const StatsPull::State result = StatsNetSession::refresh(renderer, nullptr, nullptr, BackCancel::stop, &back);
  back.waitForRelease();
  load(result);
  requestUpdate();
}

void ReadingStatsMenuActivity::openSyncSettings() {
  auto settings = makeUniqueNoThrow<KOReaderSettingsActivity>(renderer, mappedInput);
  if (!settings) {
    LOG_ERR("RSMENU", "OOM: sync settings");
    return;
  }
  startActivityForResult(std::move(settings), [this](const ActivityResult&) { load(StatsPull::state()); });
}

bool ReadingStatsMenuActivity::handleCustomInput() {
  if (iconSelected) {
    iconSelected = false;
    selectIcon(readingstats::hubIconAction(state()));
    return true;
  }
  using Button = MappedInputManager::Button;
  if (mappedInput.wasPressed(Button::NavNext)) {
    press(HubKey::Next);
    return true;
  }
  if (mappedInput.wasPressed(Button::NavPrevious)) {
    press(HubKey::Previous);
    return true;
  }
  return false;
}

bool ReadingStatsMenuActivity::handleButtons() {
  if (mappedInput.wasReleased(MappedInputManager::Button::Back)) {
    press(HubKey::Back);
    return true;
  }
  if (mappedInput.wasReleased(MappedInputManager::Button::Confirm)) {
    press(HubKey::Select);
    return true;
  }
  return false;
}

// handleCustomInput() took the presses; a held button pages through the rows and stops on the icon.
void ReadingStatsMenuActivity::navigateButtons() {
  if (!iconFocused) UiListActivity::navigateButtons();
}

void ReadingStatsMenuActivity::activateIndex(const int index) {
  const MenuRow row = readingstats::menuRowAt(index);
  if (row == MenuRow::Count) return;
  app.clearTapFlash();
  iconFocused = false;
  nav.selected = index;
  std::unique_ptr<Activity> child;
  switch (row) {
    case MenuRow::Timeline:
      child = TimelineActivity::create(renderer, mappedInput);
      break;
    case MenuRow::FinishedBooks:
      child = FinishedBooksActivity::create(renderer, mappedInput);
      break;
    case MenuRow::Rhythm:
      child = RhythmActivity::create(renderer, mappedInput);
      break;
    case MenuRow::Count:
      return;
  }
  if (child) {
    startActivityForResult(std::move(child), nullptr);
  } else {
    LOG_ERR("RSMENU", "OOM: stats screen");
  }
}

void ReadingStatsMenuActivity::drawFooter() {
  const readingstats::HubState now = state();
  const bool cancels = readingstats::pressHubKey(now, HubKey::Back).action == HubAction::Cancel;
  const char* select = "";
  switch (readingstats::pressHubKey(now, HubKey::Select).action) {
    case HubAction::OpenRow:
      select = tr(STR_SELECT);
      break;
    case HubAction::Sync:
      select = tr(STR_RS_ACTION_SYNC);
      break;
    case HubAction::OpenSyncSettings:
      select = tr(STR_RS_ACTION_OPEN_SYNC_SETTINGS);
      break;
    default:
      break;
  }
  const auto labels = mappedInput.mapLabels(cancels ? tr(STR_CANCEL) : tr(STR_BACK), select,
                                            now.syncing ? "" : tr(STR_DIR_UP), now.syncing ? "" : tr(STR_DIR_DOWN));
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
}

// As BaseTheme::drawHeader(), with the sync icon and its text in the corner.
void ReadingStatsMenuActivity::buildHeader(UiScreen& screen) {
  const auto& theme = screen.theme();
  fui::HeaderProps header;
  header.title = tr(STR_RS_HOME_ENTRY);
  header.titleText = theme.titleText;
  header.titleText.align = theme.headerTitleAlign;
  header.subtitleText = theme.smallText;
  header.subtitleText.font = fui::GfxRendererTarget::FONT_LABEL;
  header.sidePadding = theme.headerSidePadding;
  header.minTouchSize = theme.minTouchSize;
  header.borderEdges = fui::EdgeBottom;
  header.styles = theme.popup;
  if (header.styles.normal.border.kind == fui::PaintKind::None && theme.headerUnderline > 0) {
    header.styles.normal.border = fui::Paint::solid(fui::Color::Black);
    header.styles.normal.borderWidth = theme.headerUnderline;
  }
  GUI.applyHeaderStatus(renderer, header);
  const Rect rect = UITheme::getInstance().getHeaderRect(renderer, true);
  const fui::Rect band =
      BaseTheme::headerBand(renderer,
                            fui::Rect{static_cast<int16_t>(rect.x), static_cast<int16_t>(rect.y),
                                      static_cast<int16_t>(rect.width), static_cast<int16_t>(rect.height)},
                            header);
  if (gpio.hasTouch()) {
    // MappedInputManager turns a tap on the recorded rect into Back; the action only paints the button.
    static constexpr fui::ActionId PAINT_ONLY_BACK = 0xFFFF;
    header.leadingIcon = fui::bitmapFromIcon(icon_header_back_32);
    header.leadingAction = PAINT_ONLY_BACK;
    HeaderBackTapTarget::set(band.x + 4, band.y + 4 + header.actionOffsetY, header.leadingSize, header.leadingSize);
  }
  readingstats::HubCorner corner;
  if (figures) corner.syncedTime = figures->syncedTime;
  corner.focused = iconFocused;
  corner.syncing = syncing;
  char label[readingstats::kHubCornerLabelBytes];
  readingstats::setHubCorner(header, screen.frame().target(), band, corner, ACTION_SYNC, label);
  fui::header(screen.frame(), band, header);
  HeaderDate::draw(screen.frame().target(), band, header.status);
}

void ReadingStatsMenuActivity::drawChrome() {
  UITheme& theme = UITheme::getInstance();
  const auto& metrics = theme.getMetrics();
  const Rect header = theme.getHeaderRect(renderer, true);

  const Rect safe = theme.getScreenSafeArea(renderer, true);
  const int top = std::max(safe.y, header.y + header.height) + metrics.verticalSpacing;
  readingstats::HubSpace space;
  space.body = {safe.x, top, safe.width, safe.y + safe.height - metrics.verticalSpacing - top};
  space.wide = renderer.getScreenWidth() > renderer.getScreenHeight();
  space.sidePadding = metrics.contentSidePadding;
  space.minRowHeight = metrics.listWithSubtitleRowHeight;
  space.rowTextInset =
      readingstats::hubRowTextInset(metrics.listInset, metrics.listSidePadding, metrics.listScrollWidth);
  layout = readingstats::layoutHub(renderer, space, figures.get());
  readingstats::drawHub(renderer, layout, figures.get(), message);
}

void ReadingStatsMenuActivity::buildScreen(UiScreen& screen) {
  buildHeader(screen);
  // drawChrome() of the same frame set the layout.
  const readingstats::HubBox& area = layout.rows;
  screen.setContentMarginFromScreen(fui::Insets{
      static_cast<int16_t>(area.y), static_cast<int16_t>(renderer.getScreenWidth() - area.x - area.width),
      static_cast<int16_t>(renderer.getScreenHeight() - area.y - area.height), static_cast<int16_t>(area.x)});

  const int count = listCount();
  for (int i = 0; i < count; ++i) {
    const MenuRow row = readingstats::menuRowAt(i);
    fui::ListItem& item = rows[i];
    item = fui::ListItem{};
    switch (row) {
      case MenuRow::Timeline:
        item.label = tr(STR_RS_TIMELINE);
        break;
      case MenuRow::FinishedBooks:
        item.label = tr(STR_RS_FINISHED_BOOKS);
        break;
      default:
        item.label = tr(STR_RS_RHYTHM);
        break;
    }
    item.subtitle = figures ? readingstats::hubSubtitle(*figures, row) : nullptr;
    item.actionValue = static_cast<int16_t>(i);
  }

  fui::ListProps props;
  props.items = rows;
  props.count = count;
  props.action = ACTION_ROW;
  props.inputMask = fui::InputTouch;
  // layoutHub() reserved exactly these heights.
  fui::TextStyle subtitle = screen.theme().smallText;
  subtitle.maxLines = readingstats::kHubSubtitleLines;
  props.subtitleText = subtitle;
  props.rowHeight = static_cast<int16_t>(layout.rowHeight);
  props.rowGap = readingstats::kHubRowGap;
  syncListViewport(screen, props);
  if (iconFocused) {
    props.selectedIndex = -1;
    nav.followPending = false;  // the list would rebuild to find a selected row; every row is on the screen
  }
  screen.list(props);
}
#endif
