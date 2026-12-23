#if CROSSMX_READING_STATS
#include "FinishedBooksActivity.h"

#include <GfxRenderer.h>
#include <I18n.h>
#include <Logging.h>
#include <Memory.h>

#include <cstring>
#include <ctime>
#include <utility>

#include "BookStatsActivity.h"
#include "DateNote.h"
#include "MappedInputManager.h"
#include "components/CatalogScreens.h"
#include "components/UITheme.h"
#include "readingstats/LocalStats.h"
#include "readingstats/StatsCache.h"
#include "readingstats/StatsMerge.h"

namespace fui = freeink::ui;
namespace rsf = readingstats::finished;

namespace {

// Fewest rows tried before the list gives up with the error state.
constexpr size_t kMinRows = 32;

struct BuildState {
  rsf::ListRow* rows;
  size_t capacity;
  size_t count;
  uint32_t finished;
  uint32_t thisYear;
  int currentYear;
  bool datesKnown;
};

// First pass with server data: counts the finished books and marks the server books a local
// book has, so the rows block is sized before it is allocated.
struct CountState {
  StatsMerge::ServerBooks* server;
  size_t finished;
};

bool countBook(const StatsCache::Book& book, void* context) {
  auto& s = *static_cast<CountState*>(context);
  if (StatsMerge::claimLocal(*s.server, book)) s.finished++;
  return true;
}

void addRow(const StatsMerge::MergedBook& book, const uint32_t index, void* context) {
  auto& s = *static_cast<BuildState*>(context);
  s.finished++;
  if (s.currentYear > 0 && rsf::yearOfDay(book.book.finishDay) == s.currentYear) s.thisYear++;
  rsf::ListRow row;
  StatsMerge::makeListRow(book, index, s.datesKnown, row);
  s.count = rsf::insertNewestFirst(s.rows, s.count, s.capacity, row);
}

}  // namespace

std::unique_ptr<Activity> FinishedBooksActivity::create(GfxRenderer& renderer, MappedInputManager& mappedInput) {
  return makeUniqueNoThrow<FinishedBooksActivity>(renderer, mappedInput);
}

void FinishedBooksActivity::onEnter() {
  // update() can rebuild the whole cache from SD, so show that the screen is working first.
  stateMessage = tr(STR_LOADING);
  UiListActivity::onEnter();
  requestUpdateAndWait();
  loadRows();
  requestUpdate();
}

void FinishedBooksActivity::loadRows() {
  std::unique_ptr<rsf::ListRow[]> built;
  size_t count = 0;
  const char* message = nullptr;
  char text[rsf::kSummaryBytes] = {};
  std::unique_ptr<StatsMerge::ServerBooks> server;
  size_t finished = 0;
  bool othersLeftOut = false;
  // Local calendar day of today (NO_DAY while never synced) and whether book dates are known.
  const localStats::Today today = localStats::today();
  const bool datesKnown = readingstats::datesKnown(today.state);

  // update() frees its own work memory before the Summary is allocated.
  const bool updated = StatsCache::update() != StatsCache::UpdateResult::FAILED;
  std::unique_ptr<StatsCache::Summary> cache;
  if (updated) cache = makeUniqueNoThrow<StatsCache::Summary>();
  if (updated && !cache) {
    LOG_ERR("RSFIN", "OOM: stats summary");
    message = tr(STR_MEMORY_ERROR);
  } else if (!cache || !StatsCache::load(*cache)) {
    LOG_ERR("RSFIN", "Stats cache unavailable");
    message = tr(STR_FILE_OPEN_FAILED);
  } else {
    finished = cache->booksFinished;
    cache.reset();  // about 4.5 KB back before the server books and the rows
    // About 6.5 KB, kept while the rows are built. Without it the list is this device's alone.
    server = makeUniqueNoThrow<StatsMerge::ServerBooks>();
    if (!server || !StatsMerge::loadServerBooks(*server)) {
      server.reset();
      othersLeftOut = StatsMerge::othersLeftOut();
    }
    CountState counted{server.get(), 0};
    if (server && !StatsCache::forEachBook(&countBook, &counted)) {
      LOG_ERR("RSFIN", "Stats cache books unreadable");
      server.reset();
      message = tr(STR_FILE_OPEN_FAILED);
    } else if (server) {
      finished = counted.finished + StatsMerge::serverOnlyFinished(*server);
    }
    if (message == nullptr && finished == 0) message = tr(STR_RS_NO_FINISHED);
  }
  if (message == nullptr) {
    const size_t wanted = finished < rsf::kMaxRows ? finished : rsf::kMaxRows;
    // The largest free block, not the free total, decides: with less, keep fewer of the newest rows.
    size_t capacity = wanted;
    built = makeUniqueNoThrow<rsf::ListRow[]>(capacity);
    while (!built && capacity > kMinRows) {
      capacity /= 2;
      if (capacity < kMinRows) capacity = kMinRows;
      built = makeUniqueNoThrow<rsf::ListRow[]>(capacity);
    }
    if (built && capacity < wanted) {
      LOG_INF("RSFIN", "Low memory: newest %u of %u finished rows", static_cast<unsigned>(capacity),
              static_cast<unsigned>(wanted));
    }
    BuildState state{built.get(), capacity, 0, 0, 0, rsf::yearOfDay(today.day), datesKnown};
    if (!built) {
      LOG_ERR("RSFIN", "OOM: %u finished rows", static_cast<unsigned>(capacity));
      message = tr(STR_MEMORY_ERROR);
    } else if (!StatsMerge::forEachFinished(server.get(), &addRow, &state)) {
      LOG_ERR("RSFIN", "Stats cache books unreadable");
      built.reset();
      message = tr(STR_FILE_OPEN_FAILED);
    } else {
      if (state.count == 0) {
        built.reset();
        message = tr(STR_RS_NO_FINISHED);
      } else {
        count = state.count;
        rsf::formatSummary(text, sizeof(text), state.finished, state.thisYear, state.currentYear);
        // The header has room for one figure: the year's books, or all of them while the year is unknown.
        if (const char* yearPart = rsf::splitSummary(text)) memmove(text, yearPart, strlen(yearPart) + 1);
      }
    }
  }

  server.reset();

  RenderLock lock;
  rows = std::move(built);
  rowCount = count;
  stateMessage = message;
  note = readingstats::dateNote(today.state);
  readersNote = othersLeftOut ? tr(STR_RS_CUT_READERS) : nullptr;
  grouped = datesKnown;
  memcpy(summary, text, sizeof(summary));
}

void FinishedBooksActivity::provideRow(void* ctx, const uint16_t index, fui::ListItem& item) {
  auto* self = static_cast<FinishedBooksActivity*>(ctx);
  if (index >= self->rowCount) return;
  const rsf::ListRow& row = self->rows[index];
  item.label = row.title;
  item.subtitle = row.detail[0] != '\0' ? row.detail : nullptr;
  const size_t books = self->grouped ? rsf::monthGroupSize(self->rows.get(), self->rowCount, index) : 0;
  if (books > 0) {
    rsf::formatMonthHeading(self->heading, sizeof(self->heading), row.finishDay, books);
    item.sectionHeading = self->heading;
  }
  item.actionValue = static_cast<int16_t>(index);
}

void FinishedBooksActivity::activateIndex(const int index) {
  if (index < 0 || static_cast<size_t>(index) >= rowCount) return;
  app.clearTapFlash();
  nav.selected = index;
  auto child = BookStatsActivity::create(renderer, mappedInput, rows[index].bookIndex);
  if (child) {
    startActivityForResult(std::move(child), nullptr);
  } else {
    LOG_ERR("RSFIN", "OOM: book stats");
  }
}

void FinishedBooksActivity::drawFooter() {
  const bool hasRows = rowCount > 0;
  const auto labels = mappedInput.mapLabels(tr(STR_BACK), hasRows ? tr(STR_SELECT) : "", hasRows ? tr(STR_DIR_UP) : "",
                                            hasRows ? tr(STR_DIR_DOWN) : "");
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
}

void FinishedBooksActivity::drawChrome() {
  GUI.drawHeader(renderer, UITheme::getInstance().getHeaderRect(renderer, true), headerTitle(),
                 summary[0] != '\0' ? summary : nullptr);
}

void FinishedBooksActivity::buildScreen(UiScreen& screen) {
  UITheme& theme = UITheme::getInstance();
  const auto& metrics = theme.getMetrics();
  // The button hints stay on one panel edge, so they are left or right of the list in landscape.
  const Rect header = theme.getHeaderRect(renderer, true);
  const Rect safe = theme.getScreenSafeArea(renderer, true);
  screen.setContentMarginFromScreen(fui::Insets{
      static_cast<int16_t>(header.y + header.height),
      static_cast<int16_t>(renderer.getScreenWidth() - (safe.x + safe.width)),
      static_cast<int16_t>(renderer.getScreenHeight() - (safe.y + safe.height)), static_cast<int16_t>(safe.x)});
  if (stateMessage != nullptr || rowCount == 0) {
    // Wraps: the empty text is wider than a portrait screen.
    const CatalogLine message{stateMessage != nullptr ? stateMessage : tr(STR_RS_NO_FINISHED)};
    if (readersNote != nullptr) {
      catalogCenteredBlock(screen, {message, CatalogLine{readersNote}});
    } else {
      catalogCenteredBlock(screen, {message});
    }
    return;
  }
  screen.spacer(static_cast<int16_t>(metrics.verticalSpacing));
  for (const char* text : {note, readersNote}) {
    if (text == nullptr) continue;
    fui::TextStyle style = screen.theme().smallText;
    style.maxLines = 3;
    const auto side = static_cast<int16_t>(metrics.contentSidePadding);
    const auto width = static_cast<int16_t>(screen.body().width - 2 * side);
    const int16_t height = fui::measureWrappedText(screen.target(), text, style, width).height;
    screen.target().text(
        screen.takeTop(height, static_cast<int16_t>(metrics.verticalSpacing)).inset(fui::Insets{0, side, 0, side}),
        text, style);
  }

  fui::ListProps props;
  props.rowProvider = &FinishedBooksActivity::provideRow;
  props.rowProviderCtx = this;
  props.count = static_cast<uint16_t>(rowCount);
  props.action = ACTION_ROW;
  props.inputMask = fui::InputTouch;
  props.headerText = screen.theme().smallText;
  props.headerText.bold = true;
  syncListViewport(screen, props);
  screen.list(props);
}
#endif
