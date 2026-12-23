#if CROSSMX_READING_STATS
#include "SyncSplashView.h"

#include <GfxRenderer.h>

#include <string>

#include "SyncSplashModel.h"
#include "fontIds.h"
#include "images/CrossmxLogo120.h"

namespace readingstats {

namespace {
constexpr int LOGO = 120;
constexpr int LOGO_TOP_PERMILLE = 125;
constexpr int TITLE_GAP = 24;
constexpr int LINES_GAP = 44;
constexpr int SIDE_DIVISOR = 10;  // side margin: 48 px on a 480 px screen
constexpr int MARK = 20;
constexpr int MARK_GAP = 16;
constexpr int STROKE = 2;
constexpr int NOTE_GAP = 2;
constexpr int ROW_GAP = 18;
constexpr int BOTTOM_GAP = 36;

void drawMark(const GfxRenderer& renderer, const SyncSplashModel::Mark mark, const int x, const int y) {
  switch (mark) {
    case SyncSplashModel::Mark::PENDING:
      renderer.drawRect(x, y, MARK, MARK, STROKE, true);
      return;
    case SyncSplashModel::Mark::CURRENT:
      renderer.fillRect(x, y, MARK, MARK, true);
      return;
    case SyncSplashModel::Mark::DONE:
      renderer.drawLine(x + 1, y + MARK / 2, x + MARK * 2 / 5, y + MARK - 4, STROKE + 1, true);
      renderer.drawLine(x + MARK * 2 / 5, y + MARK - 4, x + MARK - 1, y + 3, STROKE + 1, true);
      return;
  }
}
}  // namespace

void drawSyncSplash(const GfxRenderer& renderer, const SyncSplashModel& model) {
  renderer.clearScreen();
  const int width = renderer.getScreenWidth();
  const int height = renderer.getScreenHeight();
  int y = height * LOGO_TOP_PERMILLE / 1000;
  renderer.drawImage(CrossmxLogo120, (width - LOGO) / 2, y, LOGO, LOGO);
  y += LOGO + TITLE_GAP;
  renderer.drawCenteredText(NOTOSANS_18_FONT_ID, y, model.title(), true, EpdFontFamily::BOLD);
  y += renderer.getLineHeight(NOTOSANS_18_FONT_ID) + LINES_GAP;

  const int margin = width / SIDE_DIVISOR;
  const int textX = margin + MARK + MARK_GAP;
  const int textWidth = width - margin - textX;
  const int lineHeight = renderer.getLineHeight(UI_12_FONT_ID);
  const int noteHeight = renderer.getLineHeight(UI_10_FONT_ID);
  for (const auto line : {SyncSplashModel::CLOCK, SyncSplashModel::BOOK, SyncSplashModel::STATISTICS}) {
    const SyncSplashModel::Row& row = model.row(line);
    if (row.hidden) continue;
    drawMark(renderer, row.mark, margin, y + (lineHeight - MARK) / 2);
    renderer.drawText(UI_12_FONT_ID, textX, y, renderer.truncatedText(UI_12_FONT_ID, row.text, textWidth).c_str());
    y += lineHeight;
    // Only the book line gets a note; its room is always kept, so nothing moves when the note comes.
    if (line == SyncSplashModel::BOOK) {
      renderer.drawText(UI_10_FONT_ID, textX, y + NOTE_GAP,
                        renderer.truncatedText(UI_10_FONT_ID, row.note, textWidth).c_str());
      y += NOTE_GAP + noteHeight;
    }
    y += ROW_GAP;
  }

  const std::string footer = renderer.truncatedText(UI_10_FONT_ID, model.footer(), width - 2 * margin);
  renderer.drawCenteredText(UI_10_FONT_ID, height - BOTTOM_GAP - noteHeight, footer.c_str());
}

}  // namespace readingstats
#endif
