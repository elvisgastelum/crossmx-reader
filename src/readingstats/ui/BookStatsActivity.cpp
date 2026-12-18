#if CROSSMX_READING_STATS
#include "BookStatsActivity.h"

#include <GfxRenderer.h>
#include <HalClock.h>
#include <I18n.h>
#include <Logging.h>
#include <Memory.h>

#include <cstdio>

#include "MappedInputManager.h"
#include "readingstats/StatsCache.h"

namespace rsf = readingstats::finished;

static_assert(rsf::kValueBytes == readingstats::PagedStatsView::kValueBytes, "row values must fit the view");

namespace {
// Chart height in the body, about a third of the X4 portrait body.
constexpr uint16_t kChartHeight = 130;

// Merges the book at bookIndex with the server cache. Returns nullptr, or the error state.
// Heap: the 3 KB Activity, freed; then the Summary and one DeviceBooks, about 4.5 KB, freed.
// For a SERVER_ROW book the 3.8 KB ServerBooks is freed before that second load.
const char* loadBook(const uint32_t bookIndex, StatsMerge::MergedBook& out, StatsMerge::Scope& scope) {
  scope = StatsMerge::Scope::THIS_DEVICE;
  StatsMerge::ServerBook entry;
  StatsMerge::OtherWeeks weeks;  // 36 B
  bool found = false;
  if ((bookIndex & StatsMerge::SERVER_ROW) != 0) {
    // The list read the same cache just before, so what fails here is memory.
    char document[statsParsers::DOCUMENT_SIZE];
    {
      auto server = makeUniqueNoThrow<StatsMerge::ServerBooks>();
      if (!server || !StatsMerge::loadServerBooks(*server)) return tr(STR_MEMORY_ERROR);
      const uint32_t index = bookIndex & ~StatsMerge::SERVER_ROW;
      if (index >= server->count || !server->books[index].finished) return tr(STR_FILE_OPEN_FAILED);
      snprintf(document, sizeof(document), "%s", server->books[index].document);
    }
    if (!StatsMerge::loadServerBook(document, entry, found, weeks)) return tr(STR_MEMORY_ERROR);
    StatsMerge::serverOnlyBook(entry, &weeks, out);
    scope = StatsMerge::Scope::ALL_DEVICES;
    return nullptr;
  }

  StatsCache::Book book{};
  if (!StatsCache::readBook(bookIndex, book)) return tr(STR_FILE_OPEN_FAILED);
  if (StatsMerge::loadServerBook(book.doc, entry, found, weeks)) {
    scope = StatsMerge::Scope::ALL_DEVICES;  // the same rule as the list
    StatsMerge::mergeBook(book, found ? &entry : nullptr, found ? &weeks : nullptr, out);
  } else {
    StatsMerge::mergeBook(book, nullptr, nullptr, out);
  }
  return nullptr;
}
}  // namespace

std::unique_ptr<Activity> BookStatsActivity::create(GfxRenderer& renderer, MappedInputManager& mappedInput,
                                                    const uint32_t bookIndex) {
  return makeUniqueNoThrow<BookStatsActivity>(renderer, mappedInput, bookIndex);
}

void BookStatsActivity::onEnter() {
  Activity::onEnter();
  StatsMerge::MergedBook book{};
  StatsMerge::Scope scope;
  const char* error = loadBook(bookIndex, book, scope);
  if (error != nullptr) LOG_ERR("RSBOOK", "Book %x unreadable", static_cast<unsigned>(bookIndex));
  {
    RenderLock lock;
    fillView(error == nullptr ? &book : nullptr, scope, error);
  }
  requestUpdate();
}

void BookStatsActivity::fillView(const StatsMerge::MergedBook* book, const StatsMerge::Scope scope, const char* error) {
  view.clear();
  if (book == nullptr) {
    view.setStateMessage(error);
  } else {
    StatsMerge::buildBookStats(*book, halClock.isAvailable(), content);
    char title[readingstats::PagedStatsView::kLabelBytes];  // cut here with "…", not silently by the view
    rsf::copyTitle(title, sizeof(title), book->book.title, book->book.doc);
    view.addHeading(title);
    view.addNote(StatsMerge::scopeText(scope));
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
