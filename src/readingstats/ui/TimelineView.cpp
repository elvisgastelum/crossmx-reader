#if CROSSMX_READING_STATS
#include "TimelineView.h"

#include <GfxRenderer.h>
#include <I18n.h>

#include <algorithm>
#include <cstdio>

#include "FinishedBooksRows.h"
#include "WrapText.h"
#include "fontIds.h"
#include "readingstats/DateFormat.h"

namespace readingstats {
namespace timeline {
namespace {

constexpr int kSummaryGap = 8;  // below the summary line
constexpr int kNoteGap = 6;     // below a note
constexpr int kDayGap = 10;     // above the name of a day
constexpr int kBookPadding = 3;
constexpr int kDotRadius = 5;
constexpr int kRailWidth = 2;
constexpr int kTextIndent = 28;  // from the left end of the rail to the text
constexpr int kColumnGap = 12;
constexpr int kSelectionInset = 8;  // the frame of the selected book, left of its text
constexpr int kSelectionRadius = 6;
constexpr int kBadgePadding = 6;
constexpr int kBadgeRadius = 4;
constexpr char kUnknown[] = "--";

int noteHeight(const GfxRenderer& renderer, const char* note, const int width) {
  return wrapText(renderer, SMALL_FONT_ID, note, 0, 0, width, false, false) * renderer.getLineHeight(SMALL_FONT_ID) +
         kNoteGap;
}

// The y of the first day on the page.
int daysTop(const Layout& layout, const Pager& pager) {
  return layout.top + (pager.showsCut() ? layout.heights.cutNote : 0);
}

// Returns the y below the note.
int drawNote(const GfxRenderer& renderer, const Area& area, const int y, const char* note) {
  wrapText(renderer, SMALL_FONT_ID, note, area.x, y, area.width, false, true);
  return y + noteHeight(renderer, note, area.width);
}

void cutNote(char (&out)[96], const int32_t day) {
  char date[kDayNameBytes / 2];
  DateFormat::formatShortDate(date, sizeof(date), static_cast<uint8_t>(finished::monthOfDay(day)),
                              static_cast<uint8_t>(finished::dayOfMonth(day)));
  snprintf(out, sizeof(out), tr(STR_RS_CUT_DAYS), date);
}

void drawRight(const GfxRenderer& renderer, const int font, const int right, const int y, const char* text) {
  renderer.drawText(font, right - renderer.getTextWidth(font, text), y, text);
}

void drawBook(const GfxRenderer& renderer, const Area& box, const TimelineStore& store,
              const TimelineStore::Entry& entry, const bool selected) {
  if (selected) {
    renderer.drawRoundedRect(box.x - kSelectionInset, box.y, box.width + kSelectionInset, box.height, 2,
                             kSelectionRadius, true);
  }
  const int titleLine = renderer.getLineHeight(UI_12_FONT_ID);
  const int right = box.x + box.width - kSelectionInset;
  int titleWidth = right - box.x;
  if (entry.finished) {
    const char* badge = tr(STR_RS_FINISHED);
    const int line = renderer.getLineHeight(SMALL_FONT_ID);
    const int width = renderer.getTextWidth(SMALL_FONT_ID, badge) + 2 * kBadgePadding;
    const int y = box.y + kBookPadding + (titleLine - line) / 2;
    renderer.drawRoundedRect(right - width, y, width, line, 1, kBadgeRadius, true);
    renderer.drawText(SMALL_FONT_ID, right - width + kBadgePadding, y, badge);
    titleWidth -= width + kColumnGap;
  }
  char title[TimelineStore::TITLE_SIZE];
  finished::copyTitle(title, sizeof(title), store.title(entry));
  renderer.drawText(UI_12_FONT_ID, box.x, box.y + kBookPadding,
                    renderer.truncatedText(UI_12_FONT_ID, title, titleWidth).c_str());
  char detail[kDetailBytes];
  formatDetail(detail, sizeof(detail), entry);
  renderer.drawText(UI_10_FONT_ID, box.x, box.y + kBookPadding + titleLine, detail);
}

}  // namespace

Layout measure(const GfxRenderer& renderer, const Area& area, const TimelineStore& store, const Notes& notes) {
  Layout out;
  out.area = area;
  out.notes = notes;
  out.top = area.y + renderer.getLineHeight(UI_10_FONT_ID) + kSummaryGap;
  for (const char* note : {notes.date, notes.held, notes.readers}) {
    if (note != nullptr) out.top += noteHeight(renderer, note, area.width);
  }
  if (store.cutDay() != StatsMath::NO_DAY) {
    char note[96];
    cutNote(note, store.cutDay());
    out.heights.cutNote = noteHeight(renderer, note, area.width);
  }
  out.heights.page = area.y + area.height - out.top;
  out.heights.day = kDayGap + renderer.getLineHeight(UI_12_FONT_ID);
  out.heights.book = 2 * kBookPadding + renderer.getLineHeight(UI_12_FONT_ID) + renderer.getLineHeight(UI_10_FONT_ID);
  out.heights.emptyDay = out.heights.day;
  return out;
}

void draw(const GfxRenderer& renderer, const Layout& layout, const Pager& pager, const TimelineStore& store) {
  const Area& area = layout.area;
  char text[96];
  formatSummary(text, sizeof(text), pager.summary());
  renderer.drawText(UI_10_FONT_ID, area.x, area.y, text);
  int y = area.y + renderer.getLineHeight(UI_10_FONT_ID) + kSummaryGap;
  for (const char* note : {layout.notes.date, layout.notes.held, layout.notes.readers}) {
    if (note != nullptr) y = drawNote(renderer, area, y, note);
  }
  if (pager.showsCut()) {
    cutNote(text, store.cutDay());
    drawNote(renderer, area, layout.top, text);
  }
  y = daysTop(layout, pager);

  const int nameLine = renderer.getLineHeight(UI_12_FONT_ID);
  const int railX = area.x + kDotRadius;
  const int textX = area.x + kTextIndent;
  const int right = area.x + area.width;
  int height = 0;
  for (int i = pager.first(); i < pager.last(); i++) height += pager.height(i);
  renderer.fillRect(railX - kRailWidth / 2, y + kDayGap, kRailWidth, height - kDayGap);

  for (int i = pager.first(); i < pager.last(); i++) {
    const bool isBook = pager.item(i).isBook();
    int bookY = y;
    if (pager.showsDay(i)) {
      const int nameY = y + kDayGap;
      const int dotY = nameY + nameLine / 2 - kDotRadius;
      renderer.fillRoundedRect(railX - kDotRadius, dotY, 2 * kDotRadius, 2 * kDotRadius, kDotRadius,
                               isBook ? Color::Black : Color::White);
      if (!isBook) {
        renderer.drawRoundedRect(railX - kDotRadius, dotY, 2 * kDotRadius, 2 * kDotRadius, 1, kDotRadius, true);
      }
      formatDayName(text, sizeof(text), pager.day(i), pager.today());
      renderer.drawText(UI_12_FONT_ID, textX, nameY, text, true, isBook ? EpdFontFamily::BOLD : EpdFontFamily::REGULAR);
      const int detailY = nameY + nameLine - renderer.getLineHeight(UI_10_FONT_ID);
      if (isBook) {
        formatTime(text, sizeof(text), pager.daySeconds(i));
        drawRight(renderer, UI_10_FONT_ID, right - kSelectionInset, detailY, text);
      } else {
        drawRight(renderer, UI_10_FONT_ID, right - kSelectionInset, detailY,
                  pager.isUnknown(i) ? kUnknown : tr(STR_RS_NO_READING));
      }
      bookY += layout.heights.day;
    }
    if (isBook) {
      drawBook(renderer, {textX, bookY, right - textX, layout.heights.book}, store, store.entry(pager.item(i).entry),
               i == pager.selected());
    }
    y += pager.height(i);
  }
}

int itemAt(const Layout& layout, const Pager& pager, const int y) {
  int top = daysTop(layout, pager);
  for (int i = pager.first(); i < pager.last(); i++) {
    const int bottom = top + pager.height(i);
    if (y >= top && y < bottom) return i;
    top = bottom;
  }
  return -1;
}

void drawMessage(const GfxRenderer& renderer, const Area& area, const char* message) {
  const int height =
      wrapText(renderer, UI_12_FONT_ID, message, 0, 0, area.width, true, false) * renderer.getLineHeight(UI_12_FONT_ID);
  wrapText(renderer, UI_12_FONT_ID, message, area.x, area.y + std::max(0, (area.height - height) / 2), area.width, true,
           true);
}

}  // namespace timeline
}  // namespace readingstats
#endif
