#if CROSSMX_READING_STATS
#include "FinishedBooksActivity.h"

#include <GfxRenderer.h>
#include <HalClock.h>
#include <I18n.h>
#include <Logging.h>
#include <Memory.h>

#include <cstring>
#include <ctime>
#include <utility>

#include "BookStatsActivity.h"
#include "MappedInputManager.h"
#include "components/UITheme.h"
#include "readingstats/StatsCache.h"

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
  bool hasClockChip;
  uint32_t index;
};

bool visitBook(const StatsCache::Book& book, void* context) {
  auto& s = *static_cast<BuildState*>(context);
  const uint32_t index = s.index++;
  if (!book.finished) return true;
  s.finished++;
  if (s.currentYear > 0 && rsf::yearOfDay(book.finishDay) == s.currentYear) s.thisYear++;
  rsf::ListRow row;
  rsf::makeListRow(book, index, s.hasClockChip, row);
  s.count = rsf::insertNewestFirst(s.rows, s.count, s.capacity, row);
  return true;
}

// Local calendar year, or 0 without a set clock.
int currentYear() {
  tm local{};
  if (!halClock.isAvailable() || !halClock.localTime(local) || local.tm_year < 100) return 0;
  return local.tm_year + 1900;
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
  } else if (cache->booksFinished == 0) {
    message = tr(STR_RS_NO_FINISHED);
  } else {
    const size_t wanted = cache->booksFinished < rsf::kMaxRows ? cache->booksFinished : rsf::kMaxRows;
    cache.reset();  // about 4.5 KB back before the rows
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
    BuildState state{built.get(), capacity, 0, 0, 0, currentYear(), halClock.isAvailable(), 0};
    if (!built) {
      LOG_ERR("RSFIN", "OOM: %u finished rows", static_cast<unsigned>(capacity));
      message = tr(STR_MEMORY_ERROR);
    } else if (!StatsCache::forEachBook(&visitBook, &state)) {
      LOG_ERR("RSFIN", "Stats cache books unreadable");
      built.reset();
      message = tr(STR_FILE_OPEN_FAILED);
    } else if (state.count == 0) {
      built.reset();
      message = tr(STR_RS_NO_FINISHED);
    } else {
      count = state.count;
      rsf::formatSummary(text, sizeof(text), state.finished, state.thisYear, state.currentYear);
    }
  }

  RenderLock lock;
  rows = std::move(built);
  rowCount = count;
  stateMessage = message;
  memcpy(summary, text, sizeof(summary));
}

void FinishedBooksActivity::provideRow(void* ctx, const uint16_t index, fui::ListItem& item) {
  auto* self = static_cast<FinishedBooksActivity*>(ctx);
  if (index >= self->rowCount) return;
  const rsf::ListRow& row = self->rows[index];
  item.label = row.title;
  item.subtitle = row.detail[0] != '\0' ? row.detail : nullptr;
  item.sectionHeading = index == 0 ? self->summary : nullptr;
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

void FinishedBooksActivity::buildScreen(UiScreen& screen) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  screen.setContentMarginFromScreen(fui::Insets{static_cast<int16_t>(metrics.topPadding + metrics.headerHeight), 0,
                                                static_cast<int16_t>(metrics.buttonHintsHeight), 0});
  if (stateMessage != nullptr || rowCount == 0) {
    screen.centeredText(stateMessage != nullptr ? stateMessage : tr(STR_RS_NO_FINISHED), screen.theme().bodyText);
    return;
  }
  screen.spacer(static_cast<int16_t>(metrics.verticalSpacing));

  fui::ListProps props;
  props.rowProvider = &FinishedBooksActivity::provideRow;
  props.rowProviderCtx = this;
  props.count = static_cast<uint16_t>(rowCount);
  props.action = ACTION_ROW;
  props.inputMask = fui::InputTouch;
  // A Spanish detail with a long month needs a second line on the narrowest rows.
  fui::TextStyle detail = screen.theme().smallText;
  detail.maxLines = 2;
  props.subtitleText = detail;
  syncListViewport(screen, props);
  screen.list(props);
}
#endif
