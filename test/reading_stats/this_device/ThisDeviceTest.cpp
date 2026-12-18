#include <I18n.h>
#include <gtest/gtest.h>

#include <memory>
#include <string>
#include <vector>

#include "EpdFont.h"
#include "ThisDeviceActivity.h"
#include "builtinFonts/ubuntu_10_regular.h"
#include "builtinFonts/ubuntu_12_bold.h"
#include "builtinFonts/ubuntu_12_regular.h"

// Which rows the This Device screen shows with and without a clock, and with no
// sessions, through fillThisDevice() and the real I18n strings.

namespace {

using readingstats::BarChartData;
using readingstats::ThisDeviceContent;

constexpr int32_t kToday = 9847;                                       // 2026-12-17, a Thursday
constexpr int32_t kFirstDay = 9394;                                    // 2025-09-20
constexpr uint32_t kLastDaysMinutes[7] = {25, 48, 55, 20, 18, 9, 42};  // Friday .. today

// Records what the screen adds, in order. Same calls as PagedStatsView.
struct RecordingView {
  struct Item {
    std::string kind;
    std::string label;
    std::string value;
    const BarChartData* chart = nullptr;
  };
  std::vector<Item> items;
  std::string state;

  bool addRow(const char* label, const char* value) {
    items.push_back({"row", label, value});
    return true;
  }
  bool addHeading(const char* text) {
    items.push_back({"heading", text, ""});
    return true;
  }
  bool addNote(const char* text) {
    items.push_back({"note", text, ""});
    return true;
  }
  bool addChart(const BarChartData* chart, uint16_t) {
    items.push_back({"chart", "", "", chart});
    return true;
  }
  void setStateMessage(const char* message) { state = message ? message : ""; }

  std::vector<std::string> labels() const {
    std::vector<std::string> out;
    for (const Item& item : items) out.push_back(item.kind == "chart" ? "<chart>" : item.label);
    return out;
  }
  std::string value(const char* label) const {
    for (const Item& item : items) {
      if (item.kind == "row" && item.label == label) return item.value;
    }
    return "<missing>";
  }
};

// 214 sessions with reading on the last seven days and on kFirstDay.
std::unique_ptr<StatsCache::Summary> sampleSummary() {
  auto s = std::make_unique<StatsCache::Summary>();
  s->sessions = 214;
  s->seconds = 48 * 3600 + 12 * 60;
  s->longestSessionSeconds = 2 * 3600 + 5 * 60;
  s->pages = 900;
  s->pagedSeconds = 600 * 60;
  s->booksFinished = 7;
  s->firstDay = kFirstDay;
  s->lastDay = kToday;
  s->days[0] = kFirstDay;
  s->daySeconds[0] = 30 * 60;
  for (uint16_t i = 0; i < 7; i++) {
    s->days[i + 1] = static_cast<uint16_t>(kToday - 6 + i);
    s->daySeconds[i + 1] = kLastDaysMinutes[i] * 60;
  }
  s->dayCount = 8;
  s->readingDays = 8;
  s->run = 7;
  s->longestRun = 7;
  return s;
}

class ThisDeviceTest : public ::testing::Test {
 protected:
  void SetUp() override { I18N.setLanguage(Language::EN); }
  void TearDown() override { I18N.setLanguage(Language::EN); }

  RecordingView fill(const StatsCache::Summary& summary, bool hasClockChip, int32_t today) {
    RecordingView view;
    readingstats::fillThisDevice(view, summary, hasClockChip, today, content);
    return view;
  }

  ThisDeviceContent content;
};

const std::vector<std::string> kTotalsRows = {"Sessions",    "Avg Session",    "Longest Session", "Pages Turned",
                                              "Pages / Min", "Books Finished", "Reading Since"};
// The Reading Since date is a note under its row: too wide for the value column.
const std::vector<std::string> kTotalsRowsWithDate = [] {
  std::vector<std::string> rows = kTotalsRows;
  rows.push_back("September 20, 2025");
  return rows;
}();

std::vector<std::string> concat(std::vector<std::string> a, const std::vector<std::string>& b) {
  a.insert(a.end(), b.begin(), b.end());
  return a;
}

TEST_F(ThisDeviceTest, WithClockShowsDayRowsChartAndTotals) {
  const auto summary = sampleSummary();
  const RecordingView view = fill(*summary, true, kToday);

  EXPECT_EQ("", view.state);
  EXPECT_EQ(concat({"Today", "7-Day Avg", "Reading Streak", "Total Time", "Last 7 Days \xc2\xb7 minutes", "<chart>"},
                   kTotalsRowsWithDate),
            view.labels());
  EXPECT_EQ("42m", view.value("Today"));
  EXPECT_EQ("31m", view.value("7-Day Avg"));  // 217 minutes / 7
  EXPECT_EQ("7 days", view.value("Reading Streak"));
  EXPECT_EQ("48h 12m", view.value("Total Time"));
  EXPECT_EQ("214", view.value("Sessions"));
  EXPECT_EQ("13m", view.value("Avg Session"));  // 173,520 s / 214, rounded down
  EXPECT_EQ("2h 05m", view.value("Longest Session"));
  EXPECT_EQ("900", view.value("Pages Turned"));
  EXPECT_EQ("1.5", view.value("Pages / Min"));
  EXPECT_EQ("7", view.value("Books Finished"));
  EXPECT_EQ("", view.value("Reading Since"));
  EXPECT_EQ("note", view.items.back().kind);

  const BarChartData* data = view.items[5].chart;
  ASSERT_EQ(&content.chart, data);
  ASSERT_EQ(7, data->count);
  EXPECT_EQ(6, data->todayIndex);
  EXPECT_TRUE(data->showValues);
  const char* const weekdays[7] = {"Fr", "Sa", "Su", "Mo", "Tu", "We", "Th"};
  for (int i = 0; i < 7; i++) {
    EXPECT_EQ(kLastDaysMinutes[i], data->values[i]) << i;
    EXPECT_STREQ(weekdays[i], data->labels[i]) << i;
  }
}

TEST_F(ThisDeviceTest, WithoutClockChipShowsOnlyTotals) {
  const auto summary = sampleSummary();
  // today is ignored without a clock chip.
  for (const int32_t today : {kToday, StatsMath::NO_DAY}) {
    const RecordingView view = fill(*summary, false, today);
    EXPECT_EQ("", view.state);
    EXPECT_EQ(concat({"Total Time"}, kTotalsRowsWithDate), view.labels()) << today;
  }
}

TEST_F(ThisDeviceTest, WithoutClockChipUndatedSessionsAddTheClockNote) {
  auto summary = sampleSummary();
  summary->undatedSessions = 12;
  const RecordingView view = fill(*summary, false, StatsMath::NO_DAY);
  EXPECT_EQ(concat({"Total Time", tr(STR_RS_CLOCK_NOT_SET)}, kTotalsRowsWithDate), view.labels());
  EXPECT_EQ("note", view.items[1].kind);
}

TEST_F(ThisDeviceTest, ClockChipWithoutDateHidesDayRowsAndAddsTheClockNote) {
  const auto summary = sampleSummary();
  const RecordingView view = fill(*summary, true, StatsMath::NO_DAY);
  EXPECT_EQ(concat({"Total Time", tr(STR_RS_CLOCK_NOT_SET)}, kTotalsRowsWithDate), view.labels());
}

TEST_F(ThisDeviceTest, SetClockWithOldUndatedSessionsHasNoClockNote) {
  auto summary = sampleSummary();
  summary->undatedSessions = 12;
  const RecordingView view = fill(*summary, true, kToday);
  for (const auto& item : view.items) EXPECT_NE(tr(STR_RS_CLOCK_NOT_SET), item.label);
}

TEST_F(ThisDeviceTest, NoSessionsShowsTheEmptyStateOnEveryBoard) {
  const StatsCache::Summary empty;
  for (const bool clock : {true, false}) {
    const RecordingView view = fill(empty, clock, clock ? kToday : StatsMath::NO_DAY);
    EXPECT_EQ(tr(STR_RS_NO_SESSIONS), view.state) << clock;
    EXPECT_TRUE(view.items.empty()) << clock;
  }
}

TEST_F(ThisDeviceTest, MissingPageCountsAndDatesShowDashes) {
  auto summary = sampleSummary();
  summary->pages = 0;
  summary->pagedSeconds = 0;
  summary->firstDay = StatsMath::NO_DAY;
  summary->dayCount = 0;
  const RecordingView view = fill(*summary, false, StatsMath::NO_DAY);
  EXPECT_EQ("--", view.value("Pages Turned"));
  EXPECT_EQ("--", view.value("Pages / Min"));
  EXPECT_EQ("--", view.value("Reading Since"));
  EXPECT_EQ(concat({"Total Time"}, kTotalsRows), view.labels());
}

// PagedStatsView puts a row's value in at most half the content width and the label
// in what is left after a 16 px gap (PagedStatsView.cpp:21, 203-207); headings are
// bold over the full width, and the Reading Since note is one UI_10 line. Content width: the narrowest portrait screen
// (480 px, X4 and X4 Pro) minus contentSidePadding 20 on both sides in every theme (BaseTheme.h:168, LyraTheme.h:19,
// RoundedRaffTheme.h:18).
TEST_F(ThisDeviceTest, SpanishAndEnglishTextFitsWithoutTruncation) {
  constexpr int kContentWidth = 480 - 2 * 20;
  constexpr int kColumnGap = 16;
  const EpdFont regular(&ubuntu_12_regular);
  const EpdFont bold(&ubuntu_12_bold);
  const EpdFont small(&ubuntu_10_regular);
  const auto width = [](const EpdFont& font, const std::string& text) {
    int w = 0, h = 0;
    font.getTextDimensions(text.c_str(), &w, &h);
    return w;
  };

  // Large figures, and every day of 2027 for the Reading Since date.
  auto summary = sampleSummary();
  summary->sessions = 99999;
  summary->seconds = 9999ull * 3600 + 59 * 60;
  summary->longestSessionSeconds = 99 * 3600 + 59 * 60;
  summary->pages = 999999;
  summary->booksFinished = 9999;
  for (const Language language : {Language::ES, Language::EN}) {
    I18N.setLanguage(language);
    for (int32_t day = 9862; day < 9862 + 365; day++) {  // 2027-01-01 .. 2027-12-31
      summary->firstDay = day;
      const RecordingView view = fill(*summary, true, kToday);
      for (const auto& item : view.items) {
        if (item.kind == "row") {
          const int valueWidth = width(regular, item.value);
          EXPECT_LE(valueWidth, kContentWidth / 2) << item.value;
          EXPECT_LE(width(regular, item.label), kContentWidth - valueWidth - kColumnGap)
              << item.label << " | " << item.value;
        } else if (item.kind == "heading") {
          EXPECT_LE(width(bold, item.label), kContentWidth) << item.label;
        }
      }
      ASSERT_EQ("note", view.items.back().kind);
      EXPECT_LE(width(small, view.items.back().label), kContentWidth) << view.items.back().label;
    }
  }
}

}  // namespace
