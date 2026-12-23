#if CROSSMX_READING_STATS
#include "BookStatsActivity.h"

#include <GfxRenderer.h>
#include <I18n.h>
#include <Logging.h>
#include <Memory.h>
#include <strings.h>

#include <cstring>

#include "DateNote.h"
#include "MappedInputManager.h"
#include "RecentBooksStore.h"
#include "WrapText.h"
#include "readingstats/LocalStats.h"
#include "readingstats/StatsCache.h"
#include "readingstats/StatsMerge.h"
#include "sync/SyncEngine.h"

namespace rsf = readingstats::finished;
namespace bookStats = readingstats::bookStats;

static_assert(rsf::kValueBytes == readingstats::PagedStatsView::kValueBytes, "row values must fit the view");

namespace {
// Chart height in the body, about a third of the X4 portrait body.
constexpr uint16_t kChartHeight = 130;

// Merges a book of this reader with the server cache. days: its per-book days, when cached. cut: the figures are this
// reader's alone although there is another reader.
void mergeLocal(const StatsCache::Book& book, StatsMerge::MergedBook& out, uint32_t& localSessions,
                std::unique_ptr<statsParsers::BookActivity>& days, bool& cut) {
  localSessions = book.sessions;  // before the merge adds the other readers'
  StatsMerge::ServerBook entry;
  bool found = false;
  const bool merged = StatsMerge::loadServerBook(book.doc, entry, found, days);
  if (!merged) cut = StatsMerge::othersLeftOut();
  if (!merged || !found) days.reset();  // mergeBook ignores them then
  StatsMerge::mergeBook(book, merged && found ? &entry : nullptr, days.get(), out);
}

// Merges the book at bookIndex with the server cache. Returns nullptr, or the error state.
// localSessions: this reader's own sessions, 0 for a book only the server knows. days: the server's
// per-book days of a local book, when cached. cut: see mergeLocal.
// Heap: for a local book, the 3 KB Activity freed, the Summary + DeviceBooks block (about 6.5 KB)
// freed, then one 1.4 KB BookActivity the caller holds until the chart is built; for a SERVER_ROW
// book, the 6.5 KB ServerBooks while loadServerBooks' blocks are allocated.
const char* loadBook(const uint32_t bookIndex, StatsMerge::MergedBook& out, uint32_t& localSessions,
                     std::unique_ptr<statsParsers::BookActivity>& days, bool& cut) {
  localSessions = 0;
  if ((bookIndex & StatsMerge::SERVER_ROW) != 0) {
    // The list read the same cache just before, so what fails here is memory.
    auto server = makeUniqueNoThrow<StatsMerge::ServerBooks>();
    if (!server || !StatsMerge::loadServerBooks(*server)) return tr(STR_MEMORY_ERROR);
    const uint32_t index = bookIndex & ~StatsMerge::SERVER_ROW;
    if (index >= server->count || !server->books[index].finished) return tr(STR_FILE_OPEN_FAILED);
    StatsMerge::serverOnlyBook(server->books[index], out);
    return nullptr;
  }

  StatsCache::Book book{};
  if (!StatsCache::readBook(bookIndex, book)) return tr(STR_FILE_OPEN_FAILED);
  mergeLocal(book, out, localSessions, days, cut);
  return nullptr;
}

// The same for the book with this document hash. A book this reader has not read takes the server's
// figures, or without them the time the other readers sent. cut: that time can miss a reader.
const char* loadBook(const char* document, StatsMerge::MergedBook& out, uint32_t& localSessions,
                     std::unique_ptr<statsParsers::BookActivity>& days, bool& cut) {
  localSessions = 0;
  StatsCache::Book book{};
  if (StatsCache::findBook(document, book)) {
    mergeLocal(book, out, localSessions, days, cut);
    return nullptr;
  }
  StatsMerge::ServerBook entry;
  bool found = false;
  const bool listed = StatsMerge::loadServerBook(document, entry, found, days) && found;
  days.reset();  // a book without local sessions has no chart
  if (!listed && !StatsMerge::loadReaderRows(document, entry, cut)) return tr(STR_FILE_OPEN_FAILED);
  StatsMerge::serverOnlyBook(entry, out);
  return nullptr;
}

// The author of the recent book with this document id, or "". Reads the SD card. Log titles are
// cut at 80 bytes, so the title only picks the candidates.
const char* findAuthor(const StatsCache::Book& book) {
  const size_t length = strlen(book.title);
  if (length == 0) return "";
  for (const auto& recent : RECENT_BOOKS.getBooks()) {
    if (recent.author.empty() || recent.title.compare(0, length, book.title) != 0) continue;
    if (strcasecmp(syncEngine::documentId(recent.path).c_str(), book.doc) == 0) return recent.author.c_str();
  }
  return "";
}
}  // namespace

std::unique_ptr<Activity> BookStatsActivity::create(GfxRenderer& renderer, MappedInputManager& mappedInput,
                                                    const uint32_t bookIndex) {
  return makeUniqueNoThrow<BookStatsActivity>(renderer, mappedInput, bookIndex);
}

std::unique_ptr<Activity> BookStatsActivity::createForDocument(GfxRenderer& renderer, MappedInputManager& mappedInput,
                                                               const char* document) {
  auto activity = makeUniqueNoThrow<BookStatsActivity>(renderer, mappedInput, 0);
  if (activity) readingstats::copyText(activity->document, sizeof(activity->document), document);
  return activity;
}

void BookStatsActivity::onEnter() {
  Activity::onEnter();
  const timeState::State state = localStats::today().state;
  StatsMerge::MergedBook book{};
  uint32_t localSessions = 0;
  std::unique_ptr<statsParsers::BookActivity> days;
  const char* error = document[0] != '\0' ? loadBook(document, book, localSessions, days, readersCut)
                                          : loadBook(bookIndex, book, localSessions, days, readersCut);
  if (error != nullptr) {
    LOG_ERR("RSBOOK", "Book %x %s unreadable", static_cast<unsigned>(bookIndex), document);
  } else {
    const bool known = readingstats::datesKnown(state);
    StatsMerge::buildBookStats(book, known, content);
    percentKnown = book.finished || localSessions > 0;
    const char* author = findAuthor(book.book);
    if (author[0] == '\0') author = book.author;
    bookStats::buildHead(book.book, book.finished, author, head);
    bookStats::buildChart(book.book, localSessions, days.get(), content, known, chart);
  }
  days.reset();
  {
    RenderLock lock;
    fillView(error, state);
  }
  requestUpdate();
}

void BookStatsActivity::fillView(const char* error, const timeState::State state) {
  view.clear();
  if (error != nullptr) {
    view.setStateMessage(error);
    return;
  }
  view.addHeading(head.title);
  if (head.author[0] != '\0') view.addNote(head.author);
  if (percentKnown) view.addProgress(head.percent);
  if (const char* note = readingstats::dateNote(state)) view.addNote(note);
  if (readersCut) view.addNote(tr(STR_RS_CUT_READERS));
  for (uint8_t i = 0; i < content.count; i++) {
    const rsf::StatRow& row = content.rows[i];
    if (row.valueBelow) {
      view.addRow(row.label, "");
      view.addNote(row.value);  // content outlives the view's draws
    } else {
      view.addRow(row.label, row.value);
    }
  }
  if (chart.count == 0) return;
  for (uint8_t i = 0; i < chart.count; i++) chartLabels[i] = chart.labels[i];
  chartData.values = chart.minutes;
  chartData.labels = chartLabels;
  chartData.count = chart.count;
  chartData.todayIndex = -1;  // the bars are the book's own history, not today's
  chartData.showValues = true;
  view.addHeading(chart.daily ? tr(STR_RS_MINUTES_PER_DAY) : tr(STR_RS_MINUTES_PER_WEEK));
  view.addChart(&chartData, kChartHeight);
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
