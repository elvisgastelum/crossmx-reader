#include <GfxRenderer.h>
#include <I18n.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "readingstats/ui/ReadingStatsMenuView.h"

// The statistics hub: its texts, and its layout at 480x800, 528x792 and 800x480 in every list theme.

namespace {

using namespace readingstats;
using Box = GfxRenderer::Box;
using Fill = GfxRenderer::Fill;

constexpr int32_t kToday = 9847;  // 2026-12-17, a Thursday
constexpr int kDays = static_cast<int>(StatsMath::CALENDAR_DAYS);

struct Screen {
  int width, height;
};
constexpr Screen kScreens[] = {{480, 800}, {528, 792}, {800, 480}};
constexpr Language kLanguages[] = {Language::EN, Language::ES};

// Theme metrics the hub reads: BaseTheme.h, LyraTheme.h and RoundedRaffTheme.h.
struct Theme {
  const char* name;
  int topPadding, verticalSpacing, rowHeight, listInset, listSidePadding;
};
constexpr Theme kThemes[] = {
    {"Classic", 5, 10, 50, 0, 20}, {"Lyra", 10, 16, 60, 20, 8}, {"RoundedRaff", 13, 10, 69, 20, 20}};
constexpr int kHeaderHeight = 84;
constexpr int kHintsHeight = 40;
constexpr int kSidePadding = 20;
constexpr int kScrollWidth = 4;
constexpr int kBezel = 9;  // the widest viewable inset of these boards (BoardConfig.h), on every edge

// As ReadingStatsMenuActivity::drawChrome() builds it.
HubSpace spaceOf(const Theme& theme, const Screen& screen) {
  HubSpace space;
  space.wide = screen.width > screen.height;
  const int top = theme.topPadding + kHeaderHeight + theme.verticalSpacing;
  const int right = screen.width - kBezel - (space.wide ? kHintsHeight : 0);
  const int bottom = screen.height - kBezel - (space.wide ? 0 : kHintsHeight) - theme.verticalSpacing;
  space.body = {kBezel, top, right - kBezel, bottom - top};
  space.sidePadding = kSidePadding;
  space.minRowHeight = theme.rowHeight;
  space.rowTextInset = hubRowTextInset(theme.listInset, theme.listSidePadding, kScrollWidth);
  return space;
}

class HubViewTest : public ::testing::Test {
 protected:
  StatsSource::View view;
  HubData data{view, {kToday, timeState::State::Trusted}};

  // Figures of the approved design: 42 min today, 38 min on average, 4 days, 218 h, 47 books, 31 this year.
  void SetUp() override {
    I18N.setLanguage(Language::EN);
    view.sessions = 300;
    view.seconds = 218 * 3600 + 5 * 60;
    view.hasDays = true;
    view.days.todaySeconds = 42 * 60;
    view.days.sevenDayAvgSeconds = 38 * 60;
    view.days.currentStreak = 4;
    view.days.tod[StatsMath::EVENING] = 3600;
    for (int i = 0; i < kDays - 3; i++) {
      view.days.calendar[i] = 1;
      view.calendarSeconds[i] = 50 * 60;
    }
    data.finished = {true, 47, 31};
    data.yesterdayTitle = "Dune";
  }
  void TearDown() override { I18N.setLanguage(Language::EN); }

  HubFigures figures() const {
    HubFigures out;
    fillHubFigures(out, data);
    return out;
  }
};

std::string subtitle(const HubFigures& figures, const MenuRow row) {
  const char* text = hubSubtitle(figures, row);
  return text != nullptr ? text : "(none)";
}

bool drew(const GfxRenderer& renderer, const std::string& text) {
  return std::any_of(renderer.texts.begin(), renderer.texts.end(),
                     [&](const GfxRenderer::Text& t) { return t.text == text; });
}

bool apart(const Box& a, const Box& b) {
  return a.x + a.width <= b.x || b.x + b.width <= a.x || a.y + a.height <= b.y || b.y + b.height <= a.y;
}

bool inside(const Box& inner, const HubBox& outer) {
  return inner.x >= outer.x && inner.y >= outer.y && inner.x + inner.width <= outer.x + outer.width &&
         inner.y + inner.height <= outer.y + outer.height;
}

// Squares of the grid: every shape but the three boxes and the smaller legend swatches.
std::vector<Box> gridCells(const GfxRenderer& renderer) {
  std::vector<Box> cells;
  const int size = renderer.shapes.size() > 3 ? renderer.shapes[3].width : 0;
  for (size_t i = 3; i < renderer.shapes.size(); i++) {
    const auto& shape = renderer.shapes[i];
    const bool swatch = i + 5 >= renderer.shapes.size();  // Light is a fill and an outline
    if (!swatch && shape.width == size) cells.push_back(shape);
  }
  return cells;
}

void expectCleanLayout(const GfxRenderer& renderer, const HubSpace& space, const HubLayout& layout,
                       const std::string& where) {
  const Box rows{layout.rows.x, layout.rows.y, layout.rows.width, layout.rows.height};
  EXPECT_TRUE(inside(rows, space.body)) << where;
  for (size_t i = 0; i < renderer.texts.size(); i++) {
    const auto& [text, box] = renderer.texts[i];
    EXPECT_TRUE(inside(box, space.body)) << where << text;
    EXPECT_TRUE(apart(box, rows)) << where << text << " over the rows";
    for (size_t j = 0; j < i; j++) {
      EXPECT_TRUE(apart(box, renderer.texts[j].box)) << where << text << " over " << renderer.texts[j].text;
    }
    for (size_t j = 0; j < renderer.shapes.size(); j++) {
      const Box& shape = renderer.shapes[j];
      if (j < 3 && inside(box, {shape.x + 2, shape.y + 2, shape.width - 4, shape.height - 4})) continue;  // in its box
      EXPECT_TRUE(apart(box, shape)) << where << text << " over a shape";
    }
  }
  for (const Box& shape : renderer.shapes) {
    EXPECT_TRUE(inside(shape, space.body)) << where;
    EXPECT_TRUE(apart(shape, rows)) << where;
  }
}

template <typename Check>
void onEveryScreen(const Check& check) {
  for (const Screen& screen : kScreens) {
    for (const Theme& theme : kThemes) {
      for (const Language language : kLanguages) {
        I18N.setLanguage(language);
        const std::string where = std::to_string(screen.width) + "x" + std::to_string(screen.height) + " " +
                                  theme.name + (language == Language::ES ? " es: " : " en: ");
        check(screen, spaceOf(theme, screen), where);
      }
    }
  }
}

TEST_F(HubViewTest, TextsOfTheApprovedDesign) {
  const HubFigures f = figures();
  EXPECT_STREQ("42m", f.boxes[0].value);
  EXPECT_STREQ("today", f.boxes[0].label);
  EXPECT_STREQ("38m", f.boxes[1].value);
  EXPECT_STREQ("7-day avg", f.boxes[1].label);
  EXPECT_STREQ("4 days", f.boxes[2].value);
  EXPECT_STREQ("Current Streak", f.boxes[2].label);
  EXPECT_STREQ("All time: 218h 05m, 47 books", f.allTime);
  EXPECT_EQ("Yesterday: Dune", subtitle(f, MenuRow::Timeline));
  EXPECT_EQ("31 this year", subtitle(f, MenuRow::FinishedBooks));
  EXPECT_EQ("Evening Reader", subtitle(f, MenuRow::Rhythm));
  EXPECT_EQ(nullptr, f.message);
  EXPECT_EQ(nullptr, f.dateNote);
  EXPECT_EQ(nullptr, f.syncNote);
}

TEST_F(HubViewTest, SpanishSplitsTheFinishedSummaryTheSameWay) {
  I18N.setLanguage(Language::ES);
  const HubFigures f = figures();
  EXPECT_STREQ("Histórico: 218 h 05 min, 47 libros", f.allTime);
  EXPECT_EQ("31 este año", subtitle(f, MenuRow::FinishedBooks));
  EXPECT_EQ("Ayer: Dune", subtitle(f, MenuRow::Timeline));
}

TEST_F(HubViewTest, NoSessionsAndNoFinishedBooksUseTheirTexts) {
  view = StatsSource::View{};
  view.hasDays = true;
  data.finished = {true, 0, 0};
  data.yesterdayTitle = nullptr;
  const HubFigures f = figures();
  EXPECT_STREQ(tr(STR_RS_NO_SESSIONS), f.message);
  EXPECT_STREQ("0m", f.boxes[0].value);
  EXPECT_EQ("(none)", subtitle(f, MenuRow::Timeline));
  EXPECT_EQ(tr(STR_RS_NO_FINISHED), subtitle(f, MenuRow::FinishedBooks));
  EXPECT_EQ("(none)", subtitle(f, MenuRow::Rhythm));
}

TEST_F(HubViewTest, NeverSyncedTimeShowsItsNoteInsteadOfTheMapAndKeepsTheTotals) {
  data.now = {StatsMath::NO_DAY, timeState::State::NeverSynced};
  data.yesterdayTitle = nullptr;
  view.hasDays = false;
  const HubFigures f = figures();
  for (const auto& box : f.boxes) EXPECT_STREQ("--", box.value);
  EXPECT_STREQ(tr(STR_RS_NEVER_SYNCED_NOTE), f.message);
  EXPECT_EQ(nullptr, f.dateNote);
  EXPECT_STREQ("All time: 218h 05m, 47 finished", f.allTime);
  EXPECT_EQ("47 finished", subtitle(f, MenuRow::FinishedBooks));
  EXPECT_EQ("(none)", subtitle(f, MenuRow::Rhythm));
}

TEST_F(HubViewTest, UnreadableBooksLeaveTheirFiguresOut) {
  data.finished = {};
  const HubFigures f = figures();
  EXPECT_STREQ("All time: 218h 05m", f.allTime);
  EXPECT_EQ("(none)", subtitle(f, MenuRow::FinishedBooks));
}

TEST_F(HubViewTest, ABookWithoutATitleIsUntitled) {
  data.yesterdayTitle = "";
  EXPECT_EQ("Yesterday: Untitled book", subtitle(figures(), MenuRow::Timeline));
}

TEST_F(HubViewTest, EstimatedDatesAndSyncProblemsHaveANote) {
  for (const auto state : {timeState::State::Drifting, timeState::State::Estimated}) {
    data.now.state = state;
    EXPECT_STREQ(tr(STR_RS_ESTIMATED_NOTE), figures().dateNote);
  }
  const struct {
    StatsPull::State state;
    const char* note;
  } kNotes[] = {{StatsPull::State::NOT_SET_UP, nullptr},
                {StatsPull::State::NEVER_SYNCED, tr(STR_RS_NEVER_SYNCED)},
                {StatsPull::State::SIGN_IN_FAILED, tr(STR_RS_SYNC_SIGN_IN_FAILED)},
                {StatsPull::State::UNSUPPORTED, tr(STR_RS_SYNC_UNSUPPORTED)},
                {StatsPull::State::FAILED, tr(STR_RS_SYNC_FAILED)},
                {StatsPull::State::NO_SESSIONS, nullptr},
                {StatsPull::State::OK, nullptr}};
  for (const auto& expected : kNotes) {
    data.sync = expected.state;
    EXPECT_STREQ(expected.note, figures().syncNote);
  }
}

TEST_F(HubViewTest, ACountWithoutTheOtherReadersHasANote) {
  EXPECT_EQ(nullptr, figures().readersNote);
  data.finished.othersLeftOut = true;
  EXPECT_STREQ(tr(STR_RS_CUT_READERS), figures().readersNote);
  data.now.state = timeState::State::Estimated;
  EXPECT_NE(nullptr, figures().dateNote);
  data.sync = StatsPull::State::FAILED;
  EXPECT_EQ(nullptr, figures().dateNote) << "the sync note asks for a sync already";
  EXPECT_NE(nullptr, figures().syncNote);
  EXPECT_NE(nullptr, figures().readersNote);
}

TEST_F(HubViewTest, SyncedTimeIsLocalAndEmptyBeforeTheFirstSync) {
  EXPECT_STREQ("", figures().syncedTime);
  const struct {
    uint32_t minuteOfDay;
    const char* time24;
    const char* time12;
  } kTimes[] = {{14 * 60 + 18, "14:18", "2:18 PM"}, {5, "00:05", "12:05 AM"}, {12 * 60 + 48, "12:48", "12:48 PM"}};
  for (const auto& expected : kTimes) {
    const int64_t local = int64_t{kToday} * 86400 + expected.minuteOfDay * 60 + 59;
    // The day numbers start at 2000-01-01.
    const int64_t utc = local + 946684800;
    data.syncedAt = static_cast<uint32_t>(utc - StatsMath::utcOffsetMinutesAt(utc) * 60);
    data.twelveHour = false;
    EXPECT_STREQ(expected.time24, figures().syncedTime);
    data.twelveHour = true;
    EXPECT_STREQ(expected.time12, figures().syncedTime);
  }
}

// A failed or cancelled run leaves the time of the last successful one in the cache.
TEST_F(HubViewTest, AFailedSyncKeepsTheSyncedTimeBesideItsNote) {
  data.syncedAt = 1797516000;
  const std::string before = figures().syncedTime;
  data.sync = StatsPull::State::FAILED;
  EXPECT_FALSE(before.empty());
  EXPECT_EQ(before, figures().syncedTime);
  EXPECT_STREQ(tr(STR_RS_SYNC_FAILED), figures().syncNote);
}

TEST_F(HubViewTest, TheMapHas84DaysAndNothingOverlapsOnAnyScreen) {
  data.now.day = kToday + 3;  // a Sunday: no day of the grid is after today
  onEveryScreen([&](const Screen& screen, const HubSpace& space, const std::string& where) {
    const HubFigures f = figures();
    const GfxRenderer renderer(screen.width, screen.height);
    const HubLayout layout = layoutHub(renderer, space, &f);
    drawHub(renderer, layout, &f, nullptr);
    expectCleanLayout(renderer, space, layout, where);

    std::vector<Box> cells = gridCells(renderer);
    const int size = cells.empty() ? 0 : cells[0].width;
    EXPECT_GE(size, 14) << where;
    std::vector<std::pair<int, int>> places;
    for (const Box& cell : cells) places.emplace_back(cell.x, cell.y);
    std::sort(places.begin(), places.end());
    places.erase(std::unique(places.begin(), places.end()), places.end());
    EXPECT_EQ(84u, places.size()) << where;

    for (const char* text : {tr(STR_RS_LAST_12_WEEKS), tr(STR_RS_LESS), tr(STR_RS_MORE), tr(STR_RS_WEEKDAY_1),
                             tr(STR_RS_WEEKDAY_3), tr(STR_RS_WEEKDAY_5), tr(STR_RS_WEEKDAY_7), f.allTime}) {
      EXPECT_TRUE(drew(renderer, text)) << where << text;
    }
    // Landscape: the map left of the figures and the rows. Portrait: below the figures, above the rows.
    if (space.wide) {
      EXPECT_LE(layout.map.x + layout.map.width, layout.boxes.x) << where;
      EXPECT_LE(layout.map.x + layout.map.width, layout.rows.x) << where;
    } else {
      EXPECT_LE(layout.boxes.y + layout.boxes.height, layout.map.y) << where;
      EXPECT_LE(layout.map.y + layout.map.height, layout.rows.y) << where;
    }
    std::printf("%scell %d\n", where.c_str(), size);
  });
}

// The most text at once: two notes, wrapped subtitles and long durations.
TEST_F(HubViewTest, TheLongestTextsStillFit) {
  data.now.state = timeState::State::Estimated;
  data.yesterdayTitle = "One Hundred Years of Solitude and Other Stories by the Same Hand";
  view.days.todaySeconds = 11 * 3600 + 53 * 60;
  view.days.sevenDayAvgSeconds = 10 * 3600 + 48 * 60;
  view.days.currentStreak = 1234;
  view.seconds = 9999 * 3600ull + 59 * 60;
  for (const auto sync : {StatsPull::State::NEVER_SYNCED, StatsPull::State::SIGN_IN_FAILED,
                          StatsPull::State::UNSUPPORTED, StatsPull::State::FAILED}) {
    for (const uint32_t finished : {0u, 128u}) {
      data.sync = sync;
      onEveryScreen([&](const Screen& screen, const HubSpace& space, const std::string& where) {
        for (const bool leftOut : {false, true}) {
          data.finished = {.known = true, .total = finished, .thisYear = finished, .othersLeftOut = leftOut};
          const HubFigures f = figures();
          const GfxRenderer renderer(screen.width, screen.height);
          const HubLayout layout = layoutHub(renderer, space, &f);
          drawHub(renderer, layout, &f, nullptr);
          expectCleanLayout(renderer, space, layout, where);
          EXPECT_EQ(leftOut, f.readersNote != nullptr);
          EXPECT_FALSE(gridCells(renderer).empty()) << where;
        }
      });
    }
  }
}

TEST_F(HubViewTest, MessagesTakeThePlaceOfTheMap) {
  onEveryScreen([&](const Screen& screen, const HubSpace& space, const std::string& where) {
    data.now = {StatsMath::NO_DAY, timeState::State::NeverSynced};
    view.hasDays = false;
    data.sync = StatsPull::State::UNSUPPORTED;
    const HubFigures f = figures();
    const GfxRenderer renderer(screen.width, screen.height);
    HubLayout layout = layoutHub(renderer, space, &f);
    drawHub(renderer, layout, &f, nullptr);
    expectCleanLayout(renderer, space, layout, where);
    EXPECT_EQ(3u, renderer.shapes.size()) << where;  // the boxes alone
    EXPECT_FALSE(drew(renderer, tr(STR_RS_LAST_12_WEEKS))) << where;

    renderer.clearScreen();
    layout = layoutHub(renderer, space, nullptr);
    drawHub(renderer, layout, nullptr, tr(STR_LOADING));
    EXPECT_TRUE(drew(renderer, tr(STR_LOADING))) << where;
    expectCleanLayout(renderer, space, layout, where);
  });
}

// Every day of a year: month labels never touch each other or leave the grid's columns.
TEST_F(HubViewTest, MonthLabelsAreCleanOnEveryDayOfAYear) {
  for (int32_t day = kToday; day < kToday + 366; day++) {
    data.now.day = day;
    const HubFigures f = figures();
    for (const Screen& screen : kScreens) {
      const HubSpace space = spaceOf(kThemes[2], screen);
      const GfxRenderer renderer(screen.width, screen.height);
      const HubLayout layout = layoutHub(renderer, space, &f);
      drawHub(renderer, layout, &f, nullptr);
      expectCleanLayout(renderer, space, layout, std::to_string(day) + ": ");
    }
  }
}

TEST_F(HubViewTest, MonthLabelsStandOverTheirFirstWeek) {
  // The weeks of 2026-09-28 to 2026-12-14: September has one column, so its label gives way to October's.
  const HubFigures f = figures();
  const Screen screen{480, 800};
  const GfxRenderer renderer(screen.width, screen.height);
  drawHub(renderer, layoutHub(renderer, spaceOf(kThemes[1], screen), &f), &f, nullptr);
  EXPECT_FALSE(drew(renderer, "Sep"));
  const std::vector<Box> cells = gridCells(renderer);
  ASSERT_GT(cells.size(), 78u);
  const auto labelX = [&](const std::string& text) {
    for (const auto& t : renderer.texts) {
      if (t.text == text) return t.box.x;
    }
    return -1;
  };
  EXPECT_EQ(cells[1 * 7].x, labelX("Oct"));   // Monday 5 October
  EXPECT_EQ(cells[5 * 7].x, labelX("Nov"));   // Monday 2 November
  EXPECT_EQ(cells[10 * 7].x, labelX("Dec"));  // Monday 7 December
}

// As the SDK list (components/lists/list.h) narrows a row: 2 px more than the scroll bar, less the row inset.
TEST_F(HubViewTest, RowTextInsetCountsTheScrollStripTheListKeeps) {
  EXPECT_EQ(46, hubRowTextInset(0, 20, 4));
  EXPECT_EQ(56, hubRowTextInset(20, 8, 4));
  EXPECT_EQ(80, hubRowTextInset(20, 20, 4));
}

TEST_F(HubViewTest, ASubtitleOnePixelTooWideReservesASecondLine) {
  HubFigures f = figures();
  const GfxRenderer renderer(480, 800);
  HubSpace space = spaceOf(kThemes[0], kScreens[0]);
  const HubLayout base = layoutHub(renderer, space, &f);
  snprintf(f.timeline, sizeof(f.timeline), "Yesterday: The Left Hand of Darkness");
  space.rowTextInset = base.rows.width - renderer.getTextWidth(UI_10_FONT_ID, f.timeline);
  const int oneLine = layoutHub(renderer, space, &f).rows.height;
  EXPECT_EQ(base.rows.height, oneLine);
  space.rowTextInset++;
  EXPECT_EQ(oneLine + renderer.getLineHeight(UI_10_FONT_ID), layoutHub(renderer, space, &f).rows.height);
}

TEST_F(HubViewTest, NoTextNamesAReader) {
  const HubFigures f = figures();
  const GfxRenderer renderer(480, 800);
  drawHub(renderer, layoutHub(renderer, spaceOf(kThemes[0], {480, 800}), &f), &f, nullptr);
  for (const auto& text : renderer.texts) {
    EXPECT_EQ(std::string::npos, text.text.find("evice")) << text.text;
  }
}

}  // namespace
