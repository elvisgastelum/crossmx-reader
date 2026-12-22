#if CROSSMX_READING_STATS
#include "SleepStyleFull.h"

#include <GfxRenderer.h>
#include <I18n.h>
#include <Logging.h>
#include <Memory.h>

#include <memory>
#include <string>
#include <vector>

#include "DateNote.h"
#include "HeatMap.h"
#include "RecentBooksStore.h"
#include "RhythmModel.h"
#if FREEINK_DEVICE_X4
#include "components/UiAppHelpers.h"
#include "components/icons/listIcons.h"
#endif
#include "fontIds.h"
#include "readingstats/LocalStats.h"
#include "readingstats/SleepStats.h"
#include "readingstats/StatsCache.h"
#include "readingstats/StatsMath.h"
#include "readingstats/StatsSource.h"
#include "util/BookProgress.h"

namespace readingstats {

namespace {

using SleepStats::FullPage;

// Layout of the Full sleep page (design preview 4-extras.html, style A), in
// portrait. Sizes scale with the screen width where the preview does.
constexpr int kTopRatioPermille = 88;  // first line at 8.8% of the height
constexpr int kFiguresGap = 40;        // between the streak line and the boxes
constexpr int kBookGap = 44;           // between the figures and the book
// Landscape has 480 px of height: smaller gaps keep the book above the last line.
constexpr int kWideTop = 16;
constexpr int kWideGap = 12;
constexpr int kMarginDivisor = 24;  // side margin: 20 px on a 480 px screen
constexpr int kBoxGap = 8;
constexpr int kBoxPadding = 12;    // above and below the text
constexpr int kBoxInset = 6;       // beside the text
constexpr int kBoxLabelLines = 2;  // "Libros terminados" needs two
constexpr int kBoxRadius = 8;
constexpr int kFrame = 2;
constexpr int kBarHeight = 16;
constexpr int kBottomGap = 36;
constexpr int kHeatGap = 28;  // around the heat map block
constexpr int kHeatMaxCell = 22;
constexpr int kHeatCellGap = 4;
constexpr int kHeatLabelGap = 6;       // between its label and the grid
constexpr int kNoteGap = 10;           // above the date note
constexpr int16_t kSyncIconSize = 32;  // the wake splash status line
constexpr int kSyncIconGap = 10;

bool isWide(const GfxRenderer& renderer) { return renderer.getScreenWidth() > renderer.getScreenHeight(); }

void drawBoxes(const GfxRenderer& renderer, const FullPage& page, const int margin, const int y, const int boxHeight) {
  const int width = renderer.getScreenWidth();
  const int boxWidth = (width - 2 * margin - 2 * kBoxGap) / 3;
  const int total = page.boxCount * boxWidth + (page.boxCount - 1) * kBoxGap;
  int x = (width - total) / 2;
  const int inner = boxWidth - 2 * kBoxInset;
  for (uint8_t i = 0; i < page.boxCount; i++, x += boxWidth + kBoxGap) {
    const FullPage::Box& box = page.boxes[i];
    renderer.drawRoundedRect(x, y, boxWidth, boxHeight, kFrame, kBoxRadius, true);
    // Long durations ("167 h 53 min") are wider than a box in UI_12 bold.
    const int valueFont =
        renderer.getTextWidth(UI_12_FONT_ID, box.value, EpdFontFamily::BOLD) <= inner ? UI_12_FONT_ID : UI_10_FONT_ID;
    const std::string value = renderer.truncatedText(valueFont, box.value, inner, EpdFontFamily::BOLD);
    const int valueWidth = renderer.getTextWidth(valueFont, value.c_str(), EpdFontFamily::BOLD);
    renderer.drawText(valueFont, x + (boxWidth - valueWidth) / 2, y + kBoxPadding, value.c_str(), true,
                      EpdFontFamily::BOLD);
    int labelY = y + kBoxPadding + renderer.getLineHeight(UI_12_FONT_ID) + 4;
    for (const std::string& line : renderer.wrappedText(SMALL_FONT_ID, box.label, inner, kBoxLabelLines)) {
      renderer.drawText(SMALL_FONT_ID, x + (boxWidth - renderer.getTextWidth(SMALL_FONT_ID, line.c_str())) / 2, labelY,
                        line.c_str());
      labelY += renderer.getLineHeight(SMALL_FONT_ID);
    }
  }
}

// Returns the y just below what it drew.
int drawBook(const GfxRenderer& renderer, const FullPage& page, const int margin, int y) {
  const int width = renderer.getScreenWidth() - 2 * margin;
  renderer.fillRect(margin, y, width, 3, true);
  y += 18;
  if (!page.hasBook) {
    for (const std::string& line : renderer.wrappedText(UI_10_FONT_ID, tr(STR_RS_SLEEP_NO_BOOK), width, 3)) {
      renderer.drawText(UI_10_FONT_ID, margin, y, line.c_str());
      y += renderer.getLineHeight(UI_10_FONT_ID);
    }
    return y;
  }
  renderer.drawText(SMALL_FONT_ID, margin, y, tr(STR_RS_CURRENTLY_READING));
  y += renderer.getLineHeight(SMALL_FONT_ID) + 4;
  const std::string title = renderer.truncatedText(UI_12_FONT_ID, page.title, width, EpdFontFamily::BOLD);
  renderer.drawText(UI_12_FONT_ID, margin, y, title.c_str(), true, EpdFontFamily::BOLD);
  if (page.author[0] != '\0') {
    y += renderer.getLineHeight(UI_12_FONT_ID) + 4;
    const std::string author = renderer.truncatedText(SMALL_FONT_ID, page.author, width);
    renderer.drawText(SMALL_FONT_ID, margin, y, author.c_str());
    y += renderer.getLineHeight(SMALL_FONT_ID) + 8;
  } else {
    y += renderer.getLineHeight(UI_12_FONT_ID) + 8;
  }
  if (page.progress < 0) return y;
  renderer.drawRoundedRect(margin, y, width, kBarHeight, kFrame, 4, true);
  const int filled = (width - 2 * kFrame) * page.progress / 100;
  if (filled > 0) renderer.fillRect(margin + kFrame, y + kFrame, filled, kBarHeight - 2 * kFrame, true);
  y += kBarHeight + 6;
  renderer.drawText(SMALL_FONT_ID, margin, y, page.progressText);
  return y + renderer.getLineHeight(SMALL_FONT_ID);
}

// The 12-week heat map between top and bottom; nothing, label included, when
// the grid does not fit.
void drawHeat(const GfxRenderer& renderer, const StatsSource::View& view, const int todayCell, const int margin,
              const int top, const int bottom) {
  const int labelHeight = renderer.getLineHeight(SMALL_FONT_ID);
  const int width = renderer.getScreenWidth() - 2 * margin;
  const HeatMap::Grid grid =
      HeatMap::fit(width, bottom - top - labelHeight - kHeatLabelGap, kHeatMaxCell, kHeatCellGap);
  if (grid.cell == 0) return;
  renderer.drawText(SMALL_FONT_ID, margin, top, tr(STR_RS_LAST_12_WEEKS));
  HeatMap::draw(renderer, margin + (width - HeatMap::gridWidth(grid)) / 2, top + labelHeight + kHeatLabelGap, grid,
                view.days.calendar, view.calendarSeconds, todayCell);
}

// The page from the top through the date note; returns the y below it.
int drawFigures(const GfxRenderer& renderer, const FullPage& page, const int margin) {
  const int width = renderer.getScreenWidth();
  const bool wide = isWide(renderer);
  const int line12 = renderer.getLineHeight(UI_12_FONT_ID);
  int y = wide ? kWideTop : renderer.getScreenHeight() * kTopRatioPermille / 1000;

  if (page.dated) {
    renderer.drawCenteredText(UI_12_FONT_ID, y, page.todayLabel);
    y += line12 + 6;
    renderer.drawCenteredText(NOTOSANS_18_FONT_ID, y, page.todayValue, true, EpdFontFamily::BOLD);
    y += renderer.getLineHeight(NOTOSANS_18_FONT_ID) + 6;
    renderer.drawCenteredText(UI_12_FONT_ID, y, page.streakLine);
    y += line12 + (wide ? kWideGap : kFiguresGap);
  }
  const int boxHeight = 2 * kBoxPadding + line12 + 4 + kBoxLabelLines * renderer.getLineHeight(SMALL_FONT_ID);
  drawBoxes(renderer, page, margin, y, boxHeight);
  y += boxHeight;
  if (page.note != nullptr) {
    const std::string note = renderer.truncatedText(SMALL_FONT_ID, page.note, width - 2 * margin);
    renderer.drawCenteredText(SMALL_FONT_ID, y + kNoteGap, note.c_str());
    y += kNoteGap + renderer.getLineHeight(SMALL_FONT_ID);
  }
  return y;
}

void drawPage(const GfxRenderer& renderer, const FullPage& page, const StatsSource::View& view, const int todayCell) {
  const int width = renderer.getScreenWidth();
  const int height = renderer.getScreenHeight();
  const int margin = width / kMarginDivisor;
  int y = drawFigures(renderer, page, margin);
  y += isWide(renderer) ? kWideGap : kBookGap;
  y = drawBook(renderer, page, margin, y);

  const int sleepingY = height - kBottomGap - renderer.getLineHeight(SMALL_FONT_ID);
  if (page.dated && view.hasDays) drawHeat(renderer, view, todayCell, margin, y + kHeatGap, sleepingY - kHeatGap);
  renderer.drawCenteredText(SMALL_FONT_ID, sleepingY, tr(STR_SLEEPING));
}

// Work memory of a page: Summary (about 4.5 KB), the StatsSource view (about 0.5 KB) and page text.
struct Work {
  StatsCache::Summary summary;
  StatsSource::View view;
  FullPage page;
};

// Updates the cache and loads the summary into new work memory; nullptr, logged, when that fails.
// Usually reads only the session just flushed; a rebuild reads the whole log.
// update() frees its own work memory before the page data is allocated.
std::unique_ptr<Work> openWork() {
  if (StatsCache::update() == StatsCache::UpdateResult::FAILED) {
    LOG_ERR("RSSLP", "Stats cache update failed");
    return nullptr;
  }
  // On the heap: localStats::load adds about 2 KB for the held sessions, and
  // StatsSource::load about 1.3 KB, each freed on return; they use no network.
  auto work = makeUniqueNoThrow<Work>();
  if (!work) {
    LOG_ERR("RSSLP", "OOM: sleep stats");
    return nullptr;
  }
  if (!localStats::load(work->summary)) {
    LOG_ERR("RSSLP", "Stats cache load failed");
    return nullptr;
  }
  return work;
}

// Reads the date, loads the StatsSource view, lets fill(work, now, today) fill the page, then applies the
// StatsSource figures to it. Returns today.
template <typename Fill>
int32_t fillWork(Work& work, Fill&& fill) {
  const localStats::Today now = localStats::today();
  const int32_t today = now.day;
  StatsSource::load(work.summary, today, work.view);
  fill(work, now, today);
  if (work.view.hasDays) applySleepDays(work.view.days, work.page);
  return today;
}

}  // namespace

bool drawSleepStyleFull(GfxRenderer& renderer, const std::function<void()>& cleanScreen) {
  // Held through the clean refresh, freed before the page refresh.
  const auto work = openWork();
  if (!work) return false;

  std::string title;
  int progress = -1;
  const auto& books = RECENT_BOOKS.getBooks();
  if (!books.empty()) {
    const RecentBook& book = books.front();
    title = book.title.empty() ? book.path.substr(book.path.find_last_of('/') + 1) : book.title;
    progress = loadBookProgress(book.path);
  }
  const int32_t today = fillWork(*work, [&](Work& w, const localStats::Today& now, const int32_t day) {
    SleepStats::fillFullPage(w.summary, datesKnown(now.state), day, title.c_str(), progress, w.page,
                             dateNote(now.state));
  });

  cleanScreen();
  renderer.clearScreen();
  drawPage(renderer, work->page, work->view, RhythmModel::calendarToday(today));
  return true;
}

#if CROSSMX_READING_STATS && FREEINK_DEVICE_X4
bool loadSyncSplashPage(const std::string& bookPath, FullPage& page) {
  const auto work = openWork();
  if (!work) return false;

  std::string title;
  std::string author;
  int progress = -1;
  if (!bookPath.empty()) {
    for (const RecentBook& book : RECENT_BOOKS.getBooks()) {
      if (book.path != bookPath) continue;
      title = book.title;
      author = book.author;
      break;
    }
    if (title.empty()) title = bookPath.substr(bookPath.find_last_of('/') + 1);
    progress = loadBookProgress(bookPath);
  }
  const SleepStats::SplashBook book{title.c_str(), author.c_str(), progress};
  fillWork(*work, [&](Work& w, const localStats::Today& now, const int32_t today) {
    SleepStats::fillSplashPage(w.summary, datesKnown(now.state), today, bookPath.empty() ? nullptr : &book, w.page,
                               dateNote(now.state));
  });
  page = work->page;
  return true;
}

void drawSyncSplashPage(GfxRenderer& renderer, const FullPage& page, const char* statusLine) {
  renderer.clearScreen();
  const int width = renderer.getScreenWidth();
  const int height = renderer.getScreenHeight();
  const int margin = width / kMarginDivisor;
  if (page.boxCount > 0) {
    const int y = drawFigures(renderer, page, margin);
    if (page.hasBook) drawBook(renderer, page, margin, y + kBookGap);
  }

  // Sync icon, gap and text, centered together on the bottom line.
  if (statusLine == nullptr || *statusLine == '\0') return;
  const int lineHeight = renderer.getLineHeight(UI_12_FONT_ID);
  const int textY = height - kBottomGap - lineHeight;
  const std::string line =
      renderer.truncatedText(UI_12_FONT_ID, statusLine, width - 2 * margin - kSyncIconSize - kSyncIconGap);
  const int total = kSyncIconSize + kSyncIconGap + renderer.getTextWidth(UI_12_FONT_ID, line.c_str());
  const int x = (width - total) / 2;
  namespace fui = freeink::ui;
  fui::GfxRendererTarget target = makeUiTarget(renderer);
  target.bitmap(fui::Rect{static_cast<int16_t>(x), static_cast<int16_t>(textY + (lineHeight - kSyncIconSize) / 2),
                          kSyncIconSize, kSyncIconSize},
                fui::bitmapFromIcon(icon_refresh_cw_32), fui::BitmapMode::Center);
  renderer.drawText(UI_12_FONT_ID, x + kSyncIconSize + kSyncIconGap, textY, line.c_str());
}
#endif

}  // namespace readingstats
#endif
