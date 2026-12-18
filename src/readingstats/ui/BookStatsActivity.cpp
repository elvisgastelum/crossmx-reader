#if CROSSMX_READING_STATS
#include "BookStatsActivity.h"

#include <GfxRenderer.h>
#include <HalClock.h>
#include <I18n.h>
#include <Logging.h>
#include <Memory.h>

#include "MappedInputManager.h"
#include "readingstats/StatsCache.h"

namespace rsf = readingstats::finished;

static_assert(rsf::kValueBytes == readingstats::PagedStatsView::kValueBytes, "row values must fit the view");

namespace {
// Chart height in the body, about a third of the X4 portrait body.
constexpr uint16_t kChartHeight = 130;
}  // namespace

std::unique_ptr<Activity> BookStatsActivity::create(GfxRenderer& renderer, MappedInputManager& mappedInput,
                                                    const uint32_t bookIndex) {
  return makeUniqueNoThrow<BookStatsActivity>(renderer, mappedInput, bookIndex);
}

void BookStatsActivity::onEnter() {
  Activity::onEnter();
  StatsCache::Book book{};
  const bool found = StatsCache::readBook(bookIndex, book);
  if (!found) LOG_ERR("RSBOOK", "Book %u unreadable", static_cast<unsigned>(bookIndex));
  {
    RenderLock lock;
    fillView(found ? &book : nullptr);
  }
  requestUpdate();
}

void BookStatsActivity::fillView(const StatsCache::Book* book) {
  view.clear();
  if (book == nullptr) {
    view.setStateMessage(tr(STR_FILE_OPEN_FAILED));
  } else {
    rsf::buildBookStats(*book, halClock.isAvailable(), content);
    char title[readingstats::PagedStatsView::kLabelBytes];  // cut here with "…", not silently by the view
    rsf::copyTitle(title, sizeof(title), book->title, book->doc);
    view.addHeading(title);
    for (uint8_t i = 0; i < content.count; i++) {
      const rsf::StatRow& row = content.rows[i];
      if (row.valueBelow) {
        view.addRow(row.label, "");
        view.addNote(row.value);  // content outlives the view's draws
      } else {
        view.addRow(row.label, row.value);
      }
    }
    if (content.weeks > 0) {
      for (uint8_t i = 0; i < content.weeks; i++) weekLabels[i] = content.weekLabels[i];
      chart.values = content.weekMinutes;
      chart.labels = weekLabels;
      chart.count = content.weeks;
      chart.todayIndex = -1;  // the weeks are the book's own history, not today's
      chart.showValues = true;
      view.addHeading(tr(STR_RS_MINUTES_PER_WEEK));
      view.addChart(&chart, kChartHeight);
    }
  }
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
