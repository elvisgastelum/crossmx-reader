#if CROSSMX_READING_STATS
#include "ReadingStatsMenuView.h"

#include <GfxRenderer.h>
#include <I18n.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <iterator>

#include "DateNote.h"
#include "FinishedBooksRows.h"
#include "HeatMap.h"
#include "ReaderType.h"
#include "RhythmModel.h"
#include "WrapText.h"
#include "fontIds.h"
#include "readingstats/DateFormat.h"

namespace readingstats {

namespace {

constexpr int kSectionGap = 12;        // between the boxes, the map and the rows
constexpr int kMapColumnPercent = 42;  // of the two landscape columns
constexpr int kBoxGap = 8;
constexpr int kBoxPadding = 10;  // above and below the text
constexpr int kBoxInset = 6;     // beside the text
constexpr int kBoxTextGap = 2;   // between the value and its label
constexpr int kBoxRadius = 8;
constexpr int kFrame = 2;
constexpr int kRowPadding = 6;     // above and below the text of a row together
constexpr int kNoteGap = 6;        // below a note
constexpr int kHeadingGap = 2;     // below the heading
constexpr int kMonthGap = 2;       // between the month labels and the grid
constexpr int kMonthSpace = 4;     // least space between two month labels
constexpr int kWeekdayGap = 6;     // between the weekday labels and the grid
constexpr int kLegendGap = 8;      // above the legend; the Sunday label can hang below a small cell
constexpr int kLegendTextGap = 6;  // between a legend text and the swatches
constexpr int kSwatch = 14;
constexpr int kSwatchGap = 4;
constexpr int kSwatches = 4;
constexpr int kAllTimeGap = 6;  // above the all-time line
constexpr int kMaxCell = 30;
constexpr int kCellGap = 4;
constexpr int kMonthLetters = 3;
constexpr char kNoValue[] = "--";

constexpr StrId kMonths[] = {
    StrId::STR_RS_MONTH_1, StrId::STR_RS_MONTH_2,  StrId::STR_RS_MONTH_3,  StrId::STR_RS_MONTH_4,
    StrId::STR_RS_MONTH_5, StrId::STR_RS_MONTH_6,  StrId::STR_RS_MONTH_7,  StrId::STR_RS_MONTH_8,
    StrId::STR_RS_MONTH_9, StrId::STR_RS_MONTH_10, StrId::STR_RS_MONTH_11, StrId::STR_RS_MONTH_12,
};
// Monday, Wednesday, Friday and Sunday: every second row of the grid.
constexpr StrId kWeekdays[] = {StrId::STR_RS_WEEKDAY_1, StrId::STR_RS_WEEKDAY_3, StrId::STR_RS_WEEKDAY_5,
                               StrId::STR_RS_WEEKDAY_7};

// Without an account the hub shows this reader's data, so NOT_SET_UP needs no note.
const char* syncNote(const StatsPull::State state) {
  switch (state) {
    case StatsPull::State::NEVER_SYNCED:
      return tr(STR_RS_NEVER_SYNCED);
    case StatsPull::State::SIGN_IN_FAILED:
      return tr(STR_RS_SYNC_SIGN_IN_FAILED);
    case StatsPull::State::UNSUPPORTED:
      return tr(STR_RS_SYNC_UNSUPPORTED);
    case StatsPull::State::FAILED:
      return tr(STR_RS_SYNC_FAILED);
    default:
      return nullptr;
  }
}

void formatLocalTime(char* out, const size_t size, const uint32_t at, const bool twelveHour) {
  const int64_t local = int64_t{at} + int64_t{StatsMath::utcOffsetMinutesAt(at)} * 60;
  const unsigned minuteOfDay = static_cast<unsigned>(((local % 86400) + 86400) % 86400 / 60);
  const unsigned hour = minuteOfDay / 60;
  const unsigned minute = minuteOfDay % 60;
  if (twelveHour) {
    snprintf(out, size, "%u:%02u %s", hour % 12 == 0 ? 12u : hour % 12, minute, hour >= 12 ? "PM" : "AM");
  } else {
    snprintf(out, size, "%02u:%02u", hour, minute);
  }
}

// The first letters of a month name: a whole name can be wider than its columns.
void shortMonth(char* out, const size_t size, const int month) {
  const char* name = I18N.get(kMonths[month - 1]);
  size_t end = 0;
  for (int letters = 0; name[end] != '\0'; ++end) {
    const bool startsLetter = (static_cast<uint8_t>(name[end]) & 0xC0) != 0x80;
    if (startsLetter && ++letters > kMonthLetters) break;
  }
  copyText(out, size, name, end);
}

int weekdayWidth(const GfxRenderer& renderer) {
  int width = 0;
  for (const StrId id : kWeekdays) width = std::max(width, renderer.getTextWidth(SMALL_FONT_ID, I18N.get(id)));
  return width;
}

// Month labels above the columns where a month starts, and the weekday labels left of the rows.
void drawMapLabels(const GfxRenderer& renderer, const int x, const int y, const HeatMap::Grid& grid,
                   const int32_t today) {
  constexpr int kWeeks = static_cast<int>(StatsMath::CALENDAR_WEEKS);
  const int lineHeight = renderer.getLineHeight(SMALL_FONT_ID);
  const int32_t firstMonday = today - StatsMath::weekday(today) - 7 * (kWeeks - 1);
  const int right = x + HeatMap::gridWidth(grid);
  int free = x;  // where the next month label may start
  for (int week = 0; week < kWeeks;) {
    const int month = finished::monthOfDay(firstMonday + 7 * week);
    int next = week + 1;
    while (next < kWeeks && finished::monthOfDay(firstMonday + 7 * next) == month) ++next;
    if (month > 0) {
      char label[16];
      shortMonth(label, sizeof(label), month);
      const int width = renderer.getTextWidth(SMALL_FONT_ID, label);
      const int labelX = std::min(x + week * grid.pitch, right - width);
      // A month with too few columns gets no label rather than one that touches the next.
      const bool fits = next == kWeeks || labelX + width + kMonthSpace <= x + next * grid.pitch;
      if (labelX >= free && fits) {
        renderer.drawText(SMALL_FONT_ID, labelX, y - kMonthGap - lineHeight, label);
        free = labelX + width + kMonthSpace;
      }
    }
    week = next;
  }
  for (int i = 0; i < static_cast<int>(std::size(kWeekdays)); ++i) {
    const char* label = I18N.get(kWeekdays[i]);
    renderer.drawText(SMALL_FONT_ID, x - kWeekdayGap - renderer.getTextWidth(SMALL_FONT_ID, label),
                      y + 2 * i * grid.pitch + (grid.cell - lineHeight) / 2, label);
  }
}

// "Less", the four shades and "More", ending at right.
void drawLegend(const GfxRenderer& renderer, const int right, const int y) {
  const int lineHeight = renderer.getLineHeight(SMALL_FONT_ID);
  const char* more = tr(STR_RS_MORE);
  const char* less = tr(STR_RS_LESS);
  int x = right - renderer.getTextWidth(SMALL_FONT_ID, more);
  renderer.drawText(SMALL_FONT_ID, x, y, more);
  x -= kLegendTextGap + kSwatches * kSwatch + (kSwatches - 1) * kSwatchGap;
  for (int i = 0; i < kSwatches; ++i) {
    HeatMap::drawCell(renderer, x + i * (kSwatch + kSwatchGap), y + (lineHeight - kSwatch) / 2, kSwatch,
                      static_cast<HeatMap::Shade>(i));
  }
  renderer.drawText(SMALL_FONT_ID, x - kLegendTextGap - renderer.getTextWidth(SMALL_FONT_ID, less), y, less);
}

void drawCenteredMessage(const GfxRenderer& renderer, const HubBox& box, const char* message) {
  const int height =
      wrapText(renderer, UI_12_FONT_ID, message, 0, 0, box.width, true, false) * renderer.getLineHeight(UI_12_FONT_ID);
  wrapText(renderer, UI_12_FONT_ID, message, box.x, box.y + std::max(0, (box.height - height) / 2), box.width, true,
           true);
}

void drawBoxes(const GfxRenderer& renderer, const HubBox& area, const HubFigures& figures) {
  const int boxWidth = (area.width - (HubFigures::kBoxes - 1) * kBoxGap) / HubFigures::kBoxes;
  int x = area.x;
  for (const HubFigures::Box& box : figures.boxes) {
    renderer.drawRoundedRect(x, area.y, boxWidth, area.height, kFrame, kBoxRadius, true);
    // Long durations ("11 h 53 min") are wider than a landscape box in UI_12.
    const int inner = boxWidth - 2 * kBoxInset;
    const int font =
        renderer.getTextWidth(UI_12_FONT_ID, box.value, EpdFontFamily::BOLD) <= inner ? UI_12_FONT_ID : UI_10_FONT_ID;
    renderer.drawText(font, x + (boxWidth - renderer.getTextWidth(font, box.value, EpdFontFamily::BOLD)) / 2,
                      area.y + kBoxPadding, box.value, true, EpdFontFamily::BOLD);
    renderer.drawText(SMALL_FONT_ID, x + (boxWidth - renderer.getTextWidth(SMALL_FONT_ID, box.label)) / 2,
                      area.y + kBoxPadding + renderer.getLineHeight(UI_12_FONT_ID) + kBoxTextGap, box.label);
    x += boxWidth + kBoxGap;
  }
}

// Returns the y below the note.
int drawNote(const GfxRenderer& renderer, const HubBox& area, const int y, const char* note) {
  if (note == nullptr) return y;
  const int lines = wrapText(renderer, SMALL_FONT_ID, note, area.x, y, area.width, false, true);
  return y + lines * renderer.getLineHeight(SMALL_FONT_ID) + kNoteGap;
}

// The heading, the labelled heat map and its legend in the area.
void drawMap(const GfxRenderer& renderer, const HubBox& area, const HubFigures& figures) {
  const int smallLine = renderer.getLineHeight(SMALL_FONT_ID);
  const int headingHeight = renderer.getLineHeight(UI_12_FONT_ID) + kHeadingGap;
  const int labels = weekdayWidth(renderer) + kWeekdayGap;
  const int above = headingHeight + smallLine + kMonthGap;
  const HeatMap::Grid grid =
      HeatMap::fit(area.width - labels, area.height - above - kLegendGap - smallLine, kMaxCell, kCellGap);
  if (grid.cell == 0) return;
  renderer.drawText(UI_12_FONT_ID, area.x, area.y, tr(STR_RS_LAST_12_WEEKS), true, EpdFontFamily::BOLD);
  const int gridX = area.x + labels + (area.width - labels - HeatMap::gridWidth(grid)) / 2;
  const int gridY = area.y + above;
  drawMapLabels(renderer, gridX, gridY, grid, figures.today);
  HeatMap::draw(renderer, gridX, gridY, grid, figures.calendar, figures.calendarSeconds,
                RhythmModel::calendarToday(figures.today));
  drawLegend(renderer, gridX + HeatMap::gridWidth(grid), gridY + HeatMap::gridHeight(grid) + kLegendGap);
}

}  // namespace

void fillHubFigures(HubFigures& out, const HubData& data) {
  const StatsSource::View& view = data.view;
  const StatsMath::ScreenDays& days = view.days;
  out.boxes[0].label = tr(STR_RS_TODAY_SHORT);
  out.boxes[1].label = tr(STR_RS_AVG_7_DAY_SHORT);
  out.boxes[2].label = tr(STR_RS_CURRENT_STREAK);
  if (view.hasDays) {
    DateFormat::formatDuration(out.boxes[0].value, sizeof(out.boxes[0].value), days.todaySeconds);
    DateFormat::formatDuration(out.boxes[1].value, sizeof(out.boxes[1].value), days.sevenDayAvgSeconds);
    snprintf(out.boxes[2].value, sizeof(out.boxes[2].value), tr(STR_RS_DAYS),
             static_cast<unsigned>(days.currentStreak));
  } else {
    for (HubFigures::Box& box : out.boxes) snprintf(box.value, sizeof(box.value), "%s", kNoValue);
  }
  memcpy(out.calendar, days.calendar, sizeof(out.calendar));
  memcpy(out.calendarSeconds, view.calendarSeconds, sizeof(out.calendarSeconds));
  out.today = view.hasDays ? data.now.day : StatsMath::NO_DAY;

  const char* note = readingstats::dateNote(data.now.state);
  const bool dated = datesKnown(data.now.state);
  out.dateNote = dated ? note : nullptr;
  if (view.sessions == 0) {
    out.message = tr(STR_RS_NO_SESSIONS);
  } else if (!dated) {
    out.message = note;
  } else {
    out.message = view.hasDays ? nullptr : tr(STR_RS_CLOCK_NOT_SET);
  }
  out.syncNote = syncNote(data.sync);
  out.readersNote = data.finished.othersLeftOut ? tr(STR_RS_CUT_READERS) : nullptr;
  // Three notes leave no room for the map; the date note matters least.
  if (out.syncNote != nullptr && out.readersNote != nullptr) out.dateNote = nullptr;
  out.syncedTime[0] = '\0';
  if (data.syncedAt != 0) formatLocalTime(out.syncedTime, sizeof(out.syncedTime), data.syncedAt, data.twelveHour);

  // The books go to the all-time line and the year to the row; without a year both show the books.
  const int year = finished::yearOfDay(data.now.day);
  char books[finished::kSummaryBytes] = {};
  if (data.finished.known) {
    finished::formatSummary(books, sizeof(books), data.finished.total, data.finished.thisYear, year);
  }
  const char* yearPart = finished::splitSummary(books);
  if (data.finished.known && data.finished.total == 0) {
    copyText(out.finished, sizeof(out.finished), tr(STR_RS_NO_FINISHED));
  } else {
    copyText(out.finished, sizeof(out.finished), yearPart != nullptr ? yearPart : books);
  }

  char time[24];
  DateFormat::formatDuration(time, sizeof(time), static_cast<uint32_t>(std::min<uint64_t>(view.seconds, UINT32_MAX)));
  snprintf(out.allTime, sizeof(out.allTime), books[0] != '\0' ? "%s: %s, %s" : "%s: %s", tr(STR_RS_ALL_TIME), time,
           books);

  out.timeline[0] = '\0';
  if (data.yesterdayTitle != nullptr) {
    char title[statsParsers::BOOK_TITLE_SIZE];
    finished::copyTitle(title, sizeof(title), data.yesterdayTitle);
    snprintf(out.timeline, sizeof(out.timeline), tr(STR_RS_YESTERDAY), title);
  }

  uint8_t shares[RhythmModel::kBuckets];
  out.rhythm =
      view.hasDays && RhythmModel::shares(days.tod, shares) ? readerType(RhythmModel::headline(days.tod)) : nullptr;
}

const char* hubSubtitle(const HubFigures& figures, const MenuRow row) {
  const char* text = nullptr;
  switch (row) {
    case MenuRow::Timeline:
      text = figures.timeline;
      break;
    case MenuRow::FinishedBooks:
      text = figures.finished;
      break;
    case MenuRow::Rhythm:
      text = figures.rhythm;
      break;
    case MenuRow::Count:
      break;
  }
  return text != nullptr && text[0] != '\0' ? text : nullptr;
}

HubLayout layoutHub(const GfxRenderer& renderer, const HubSpace& space, const HubFigures* figures) {
  const HubBox& body = space.body;
  const int subtitleLine = renderer.getLineHeight(UI_10_FONT_ID);
  HubLayout out;
  out.rowHeight = std::max(space.minRowHeight, renderer.getLineHeight(UI_12_FONT_ID) + subtitleLine + kRowPadding);
  out.boxes.height =
      2 * kBoxPadding + renderer.getLineHeight(UI_12_FONT_ID) + kBoxTextGap + renderer.getLineHeight(SMALL_FONT_ID);

  // Portrait has one column; landscape gives the boxes the wider one.
  const int columns = body.width - (space.wide ? 4 : 2) * space.sidePadding;
  out.map.x = body.x + space.sidePadding;
  out.map.width = space.wide ? columns * kMapColumnPercent / 100 : columns;
  out.boxes.x = space.wide ? out.map.x + out.map.width + 2 * space.sidePadding : out.map.x;
  out.boxes.y = body.y;
  out.boxes.width = space.wide ? columns - out.map.width : columns;

  // The list brings its own side padding.
  out.rows.x = out.boxes.x - space.sidePadding;
  out.rows.width = out.boxes.width + 2 * space.sidePadding;
  int extraLines = 0;
  for (int i = 0; figures != nullptr && i < menuRowCount(); ++i) {
    const char* subtitle = hubSubtitle(*figures, menuRowAt(i));
    const int lines =
        wrapText(renderer, UI_10_FONT_ID, subtitle, 0, 0, out.rows.width - space.rowTextInset, false, false);
    extraLines += std::clamp(lines, 1, kHubSubtitleLines) - 1;
  }
  out.rows.height = menuRowCount() * out.rowHeight + (menuRowCount() - 1) * kHubRowGap + extraLines * subtitleLine;

  if (space.wide) {
    out.rows.y = out.boxes.y + out.boxes.height + kSectionGap;
    out.map.y = body.y;
    out.map.height = body.height;
  } else {
    out.rows.y = body.y + body.height - out.rows.height;
    out.map.y = out.boxes.y + out.boxes.height + kSectionGap;
    out.map.height = out.rows.y - kSectionGap - out.map.y;
  }
  return out;
}

void drawHub(const GfxRenderer& renderer, const HubLayout& layout, const HubFigures* figures, const char* message) {
  if (figures == nullptr) {
    if (message != nullptr) drawCenteredMessage(renderer, layout.map, message);
    return;
  }
  drawBoxes(renderer, layout.boxes, *figures);

  HubBox map = layout.map;
  map.y = drawNote(renderer, layout.map, map.y, figures->dateNote);
  map.y = drawNote(renderer, layout.map, map.y, figures->syncNote);
  map.y = drawNote(renderer, layout.map, map.y, figures->readersNote);
  const int allTimeY = layout.map.y + layout.map.height - renderer.getLineHeight(UI_10_FONT_ID);
  map.height = allTimeY - kAllTimeGap - map.y;
  if (figures->message != nullptr) {
    drawCenteredMessage(renderer, map, figures->message);
  } else {
    drawMap(renderer, map, *figures);
  }
  // Thousands of hours in Spanish are wider than the landscape column in UI_10.
  const bool fits = renderer.getTextWidth(UI_10_FONT_ID, figures->allTime) <= layout.map.width;
  renderer.drawText(fits ? UI_10_FONT_ID : SMALL_FONT_ID, layout.map.x, allTimeY, figures->allTime);
}

}  // namespace readingstats
#endif
