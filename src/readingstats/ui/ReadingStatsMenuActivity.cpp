#if CROSSMX_READING_STATS
#include "ReadingStatsMenuActivity.h"

#include <GfxRenderer.h>
#include <I18n.h>
#include <Logging.h>
#include <Memory.h>

#include <algorithm>
#include <cstring>
#include <utility>

#include "FinishedBooksActivity.h"
#include "FinishedBooksRows.h"
#include "MappedInputManager.h"
#include "RhythmActivity.h"
#include "RhythmModel.h"
#include "components/UITheme.h"
#include "readingstats/LocalStats.h"
#include "readingstats/StatsCache.h"
#include "readingstats/StatsMerge.h"
#include "readingstats/StatsSource.h"
#include "readingstats/TimelineStore.h"
#include "readingstats/sync/StatsPull.h"

namespace fui = freeink::ui;

namespace {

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
  requestUpdateAndWait();
  load();
  requestUpdate();
}

void ReadingStatsMenuActivity::load() {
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
    data.sync = StatsPull::state();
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
}

void ReadingStatsMenuActivity::activateIndex(const int index) {
  const MenuRow row = readingstats::menuRowAt(index);
  if (row == MenuRow::Count) return;
  app.clearTapFlash();
  nav.selected = index;
  if (!readingstats::menuRowOpens(row)) return;
  std::unique_ptr<Activity> child = row == MenuRow::Rhythm ? RhythmActivity::create(renderer, mappedInput)
                                                           : FinishedBooksActivity::create(renderer, mappedInput);
  if (child) {
    startActivityForResult(std::move(child), nullptr);
  } else {
    LOG_ERR("RSMENU", "OOM: stats screen");
  }
}

void ReadingStatsMenuActivity::drawFooter() {
  const bool opens = readingstats::menuRowOpens(readingstats::menuRowAt(nav.selected));
  const auto labels =
      mappedInput.mapLabels(tr(STR_BACK), opens ? tr(STR_SELECT) : "", tr(STR_DIR_UP), tr(STR_DIR_DOWN));
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
}

void ReadingStatsMenuActivity::drawChrome() {
  UITheme& theme = UITheme::getInstance();
  const auto& metrics = theme.getMetrics();
  const Rect header = theme.getHeaderRect(renderer, true);
  GUI.drawHeader(renderer, header, tr(STR_RS_HOME_ENTRY));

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
  screen.list(props);
}
#endif
