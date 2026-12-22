#if CROSSMX_READING_STATS
#include "SleepStyleBand.h"

#include <GfxRenderer.h>
#include <Logging.h>
#include <Memory.h>

#include <algorithm>
#include <memory>
#include <vector>

#include "DateNote.h"
#include "fontIds.h"
#include "readingstats/LocalStats.h"
#include "readingstats/StatsMath.h"
#include "readingstats/StatsSource.h"
#include "util/BookProgress.h"

namespace readingstats {

namespace {

// Layout of the band (design preview 4-extras.html, style B), in portrait:
// 18.8% of the screen height (150 px of 800), a 3 px rule on top, three columns.
// In landscape the height comes from the same long side, so the text still fits.
constexpr int kHeightPermille = 188;
constexpr int kRule = 3;
constexpr int kMarginDivisor = 24;  // side margin: 20 px on a 480 px screen
constexpr int kCellInset = 6;       // beside the text in a column
constexpr int kDateGap = 10;
constexpr int kLabelGap = 4;
constexpr int kMessageLines = 3;

// The band being drawn into the cover frame; set only inside drawSleepStyleBand.
const SleepBand* activeBand = nullptr;
bool activeBandDrawn = false;

int bandTop(const GfxRenderer& renderer) {
  const int height = renderer.getScreenHeight();
  return height - std::max(renderer.getScreenWidth(), height) * kHeightPermille / 1000;
}

void drawCells(const GfxRenderer& renderer, const SleepBand& band, const int margin, int y) {
  const int width = renderer.getScreenWidth();
  const int cellWidth = (width - 2 * margin) / SleepBand::kMaxCells;
  const int inner = cellWidth - 2 * kCellInset;
  int x = (width - band.cellCount * cellWidth) / 2;
  const int valueHeight = renderer.getLineHeight(NOTOSANS_18_FONT_ID);
  for (uint8_t i = 0; i < band.cellCount; i++, x += cellWidth) {
    const SleepBand::Cell& cell = band.cells[i];
    // "23h 59m" can be wider than a column in Noto Sans 18 bold.
    const int valueFont = renderer.getTextWidth(NOTOSANS_18_FONT_ID, cell.value, EpdFontFamily::BOLD) <= inner
                              ? NOTOSANS_18_FONT_ID
                              : UI_12_FONT_ID;
    const std::string value = renderer.truncatedText(valueFont, cell.value, inner, EpdFontFamily::BOLD);
    const int valueY = y + valueHeight - renderer.getLineHeight(valueFont);
    renderer.drawText(valueFont,
                      x + (cellWidth - renderer.getTextWidth(valueFont, value.c_str(), EpdFontFamily::BOLD)) / 2,
                      valueY, value.c_str(), true, EpdFontFamily::BOLD);
    const std::string label = renderer.truncatedText(SMALL_FONT_ID, cell.label, inner);
    renderer.drawText(SMALL_FONT_ID, x + (cellWidth - renderer.getTextWidth(SMALL_FONT_ID, label.c_str())) / 2,
                      y + valueHeight + kLabelGap, label.c_str());
  }
}

void drawBand(const GfxRenderer& renderer, const SleepBand& band) {
  const int width = renderer.getScreenWidth();
  const int height = renderer.getScreenHeight();
  const int margin = width / kMarginDivisor;
  const int top = bandTop(renderer);
  renderer.fillRect(0, top, width, height - top, false);
  renderer.fillRect(0, top, width, kRule, true);

  // Content is centered between the rule and the bottom edge.
  const int areaTop = top + kRule;
  const int areaHeight = height - areaTop;
  if (band.message != nullptr) {
    const std::vector<std::string> lines =
        renderer.wrappedText(UI_10_FONT_ID, band.message, width - 2 * margin, kMessageLines);
    const int lineHeight = renderer.getLineHeight(UI_10_FONT_ID);
    int y = areaTop + (areaHeight - static_cast<int>(lines.size()) * lineHeight) / 2;
    for (const std::string& line : lines) {
      renderer.drawCenteredText(UI_10_FONT_ID, y, line.c_str());
      y += lineHeight;
    }
    return;
  }
  const int dateHeight = band.dateLine[0] != '\0' ? renderer.getLineHeight(UI_10_FONT_ID) + kDateGap : 0;
  const int noteHeight = band.note != nullptr ? renderer.getLineHeight(SMALL_FONT_ID) + kDateGap : 0;
  const int cellsHeight =
      renderer.getLineHeight(NOTOSANS_18_FONT_ID) + kLabelGap + renderer.getLineHeight(SMALL_FONT_ID);
  int y = areaTop + (areaHeight - dateHeight - cellsHeight - noteHeight) / 2;
  if (dateHeight > 0) {
    renderer.drawCenteredText(UI_10_FONT_ID, y, band.dateLine);
    y += dateHeight;
  }
  drawCells(renderer, band, margin, y);
  if (band.note != nullptr) {
    y += cellsHeight + kDateGap;
    const std::string note = renderer.truncatedText(SMALL_FONT_ID, band.note, width - 2 * margin);
    renderer.drawCenteredText(SMALL_FONT_ID, y, note.c_str());
  }
}

}  // namespace

SleepBandResult drawSleepStyleBand(GfxRenderer& renderer, const SleepBandImage image, const std::string& bookPath,
                                   const std::function<void()>& drawImage, const std::function<void()>& cleanScreen) {
  // Usually reads only the session just flushed; a rebuild reads the whole log.
  if (StatsCache::update() == StatsCache::UpdateResult::FAILED) {
    LOG_ERR("RSSLP", "Stats cache update failed");
    return SleepBandResult::Failed;
  }
  // Under 200 bytes, held while the cover is decoded and shown.
  const auto band = makeUniqueNoThrow<SleepBand>();
  if (!band) {
    LOG_ERR("RSSLP", "OOM: sleep band");
    return SleepBandResult::Failed;
  }
  const bool hasBook = !bookPath.empty();
  const bool tryImage = hasBook || image == SleepBandImage::Custom;
  {
    // Summary (about 4.5 KB), the StatsSource view (about 0.5 KB) and Full page
    // figures: freed before the image decode needs the memory. localStats::load adds
    // about 2 KB for the held sessions, and StatsSource::load about 1.3 KB, each freed
    // on return; they use no network.
    struct Work {
      StatsCache::Summary summary;
      StatsSource::View view;
      SleepStats::FullPage page;
    };
    const auto work = makeUniqueNoThrow<Work>();
    if (!work) {
      LOG_ERR("RSSLP", "OOM: sleep stats");
      return SleepBandResult::Failed;
    }
    if (!localStats::load(work->summary)) {
      LOG_ERR("RSSLP", "Stats cache load failed");
      return SleepBandResult::Failed;
    }
    const int progress = hasBook ? loadBookProgress(bookPath) : -1;
    const localStats::Today now = localStats::today();
    const int32_t today = now.day;
    StatsSource::load(work->summary, today, work->view);
    fillSleepBand(work->summary, datesKnown(now.state), today, tryImage, progress, work->page, *band,
                  work->view.hasDays ? &work->view.days : nullptr, dateNote(now.state));
  }

  if (tryImage) {
    activeBand = band.get();
    activeBandDrawn = false;
    drawImage();
    activeBand = nullptr;
    if (activeBandDrawn) return SleepBandResult::Shown;
    // The upstream renderer found no image and only cleaned to white.
    setSleepBandNoImage(*band, image);
  } else {
    cleanScreen();
  }
  renderer.clearScreen();
  drawBand(renderer, *band);
  return SleepBandResult::Drawn;
}

bool sleepBandActive() { return activeBand != nullptr; }

void drawSleepBand(const GfxRenderer& renderer) {
  if (activeBand == nullptr) return;
  drawBand(renderer, *activeBand);
  activeBandDrawn = true;
}

void drawSleepBandPlane(const GfxRenderer& renderer, const bool absolute) {
  if (activeBand == nullptr) return;
  if (absolute) {
    drawBand(renderer, *activeBand);
    return;
  }
  const int top = bandTop(renderer);
  renderer.fillRect(0, top, renderer.getScreenWidth(), renderer.getScreenHeight() - top, true);
}

}  // namespace readingstats
#endif
