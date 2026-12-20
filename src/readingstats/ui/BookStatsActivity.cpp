#if CROSSMX_READING_STATS
#include "BookStatsActivity.h"

#include <GfxRenderer.h>
#include <I18n.h>
#include <Logging.h>
#include <Memory.h>

#include "DateNote.h"
#include "MappedInputManager.h"
#include "readingstats/LocalStats.h"
#include "readingstats/StatsCache.h"

namespace rsf = readingstats::finished;

static_assert(rsf::kValueBytes == readingstats::PagedStatsView::kValueBytes, "row values must fit the view");

namespace {
// Chart height in the body, about a third of the X4 portrait body.
constexpr uint16_t kChartHeight = 130;

// Merges the book at bookIndex with the server cache. Returns nullptr, or the error state.
// Heap: for a local book, the 3 KB Activity freed, the Summary + DeviceBooks block (about 3.4 KB)
// freed, then one 1.4 KB BookActivity for the chart; for a SERVER_ROW book, the 3.2 KB ServerBooks
// while loadServerBooks' blocks are allocated.
const char* loadBook(const uint32_t bookIndex, StatsMerge::MergedBook& out, StatsMerge::Scope& scope) {
  scope = StatsMerge::Scope::THIS_DEVICE;
  if ((bookIndex & StatsMerge::SERVER_ROW) != 0) {
    // The list read the same cache just before, so what fails here is memory.
    auto server = makeUniqueNoThrow<StatsMerge::ServerBooks>();
    if (!server || !StatsMerge::loadServerBooks(*server)) return tr(STR_MEMORY_ERROR);
    const uint32_t index = bookIndex & ~StatsMerge::SERVER_ROW;
    if (index >= server->count || !server->books[index].finished) return tr(STR_FILE_OPEN_FAILED);
    StatsMerge::serverOnlyBook(server->books[index], out);
    scope = StatsMerge::Scope::ALL_DEVICES;
    return nullptr;
  }

  StatsCache::Book book{};
  if (!StatsCache::readBook(bookIndex, book)) return tr(STR_FILE_OPEN_FAILED);
  StatsMerge::ServerBook entry;
  bool found = false;
  std::unique_ptr<statsParsers::BookActivity> days;
  if (StatsMerge::loadServerBook(book.doc, entry, found, days)) {
    scope = StatsMerge::Scope::ALL_DEVICES;  // the same rule as the list
    StatsMerge::mergeBook(book, found ? &entry : nullptr, days.get(), out);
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
    const localStats::Today today = localStats::today();
    StatsMerge::buildBookStats(*book, readingstats::datesKnown(today.state), content);
    char title[readingstats::PagedStatsView::kLabelBytes];  // cut here with "…", not silently by the view
    rsf::copyTitle(title, sizeof(title), book->book.title, book->book.doc);
    view.addHeading(title);
    view.addNote(StatsMerge::scopeText(scope));
    if (const char* note = readingstats::dateNote(today.state)) view.addNote(note);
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
