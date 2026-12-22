#include <GfxRenderer.h>
#include <HalStorage.h>
#include <I18n.h>
#include <gtest/gtest.h>

#include <cstdio>
#include <cstring>
#include <memory>
#include <string>

#include "BarChart.h"
#include "BookStatsModel.h"

// The Book Stats chart (day or week), its log scan, the title block, the six rows
// and the progress bar.

namespace {

using namespace readingstats;
using namespace readingstats::bookStats;
using StatsMath::NO_DAY;

constexpr char kDoc[] = "0123456789abcdef0123456789abcdef";
constexpr char kOtherDoc[] = "ffffffffffffffffffffffffffffffff";
constexpr int32_t kMar30 = 9585;  // 2026-03-30

std::string line(const char* doc, const int32_t day, const uint32_t seconds) {
  char out[200];
  const long long start =
      day == NO_DAY ? 1000 : SessionLogReader::MIN_DATED_START + static_cast<long long>(day) * 86400 + 43200;
  snprintf(out, sizeof(out), "{\"doc\":\"%s\",\"start\":%lld,\"secs\":%u,\"tz\":0}\n", doc, start,
           static_cast<unsigned>(seconds));
  return out;
}

void writeLog(const std::string& text) { fake::add(SessionLogReader::LOG_PATH, text); }

StatsCache::Book bookOf(const int32_t first, const int32_t last) {
  StatsCache::Book b{};
  snprintf(b.doc, sizeof(b.doc), "%s", kDoc);
  snprintf(b.title, sizeof(b.title), "Dune");
  b.firstDay = first;
  b.lastDay = last;
  b.finishDay = NO_DAY;
  b.newestWeek = NO_DAY;
  return b;
}

std::unique_ptr<statsParsers::BookActivity> serverDays(std::initializer_list<std::pair<int32_t, uint32_t>> daySeconds) {
  auto days = std::make_unique<statsParsers::BookActivity>();
  for (const auto& [day, seconds] : daySeconds) {
    days->days[days->dayCount] = {};
    days->days[days->dayCount].day = day;
    days->days[days->dayCount].seconds = seconds;
    days->dayCount++;
  }
  return days;
}

finished::BookStatsRows twoWeeks() {
  finished::BookStatsRows rows;
  rows.weeks = 2;
  rows.weekMinutes[0] = 11;
  rows.weekMinutes[1] = 22;
  snprintf(rows.weekLabels[0], sizeof(rows.weekLabels[0]), "W13");
  snprintf(rows.weekLabels[1], sizeof(rows.weekLabels[1]), "W14");
  return rows;
}

class BookStatsModelTest : public ::testing::Test {
 protected:
  void SetUp() override {
    fake::reset();
    I18N.setLanguage(Language::EN);
  }
  Chart chartOf(const StatsCache::Book& book, const uint32_t sessions,
                const statsParsers::BookActivity* days = nullptr) {
    Chart chart;
    buildChart(book, sessions, days, twoWeeks(), true, chart);
    return chart;
  }
};

TEST_F(BookStatsModelTest, DailyUpToFourteenDaysWeeklyAfter) {
  static_assert(isDaily({100, 100}), "one day");
  static_assert(isDaily({100, 100 + kMaxDailyDays - 1}), "fourteen days");
  static_assert(!isDaily({100, 100 + kMaxDailyDays}), "fifteen days");
  static_assert(!isDaily({NO_DAY, NO_DAY}), "unknown");

  writeLog(line(kDoc, kMar30, 600) + line(kDoc, kMar30 + 13, 120));
  Chart chart = chartOf(bookOf(kMar30, kMar30 + 13), 2);
  EXPECT_TRUE(chart.daily);
  ASSERT_EQ(14, chart.count);
  EXPECT_EQ(10u, chart.minutes[0]);
  EXPECT_EQ(0u, chart.minutes[1]);
  EXPECT_EQ(2u, chart.minutes[13]);

  writeLog(line(kDoc, kMar30, 600) + line(kDoc, kMar30 + 14, 120));
  chart = chartOf(bookOf(kMar30, kMar30 + 14), 2);
  EXPECT_FALSE(chart.daily);
  ASSERT_EQ(2, chart.count);
  EXPECT_EQ(22u, chart.minutes[1]);
  EXPECT_STREQ("W14", chart.labels[1]);
}

TEST_F(BookStatsModelTest, DailyLabelsAreDaysOfTheMonthAcrossMonths) {
  writeLog(line(kDoc, kMar30, 60) + line(kDoc, kMar30 + 3, 60));
  const Chart chart = chartOf(bookOf(kMar30, kMar30 + 3), 2);
  ASSERT_EQ(4, chart.count);
  const char* labels[] = {"30", "31", "1", "2"};
  for (int i = 0; i < 4; i++) EXPECT_STREQ(labels[i], chart.labels[i]);
}

TEST_F(BookStatsModelTest, OneDayBookHasOneBar) {
  writeLog(line(kDoc, kMar30, 90));
  const Chart chart = chartOf(bookOf(kMar30, kMar30), 1);
  EXPECT_TRUE(chart.daily);
  ASSERT_EQ(1, chart.count);
  EXPECT_EQ(1u, chart.minutes[0]);
}

TEST_F(BookStatsModelTest, NoChartWithoutDatesKnownDaysOrLocalSessions) {
  writeLog(line(kDoc, kMar30, 600));
  Chart chart;
  buildChart(bookOf(kMar30, kMar30), 1, nullptr, twoWeeks(), false, chart);
  EXPECT_EQ(0, chart.count);                               // never synced
  EXPECT_EQ(0, chartOf(bookOf(kMar30, kMar30), 0).count);  // only the server knows the book
  chart = chartOf(bookOf(NO_DAY, NO_DAY), 1);  // every session undated: the weeks, which are empty on a device
  EXPECT_FALSE(chart.daily);
}

TEST_F(BookStatsModelTest, NoReadingIsNoChartAndLeadingEmptyDaysAreLeftOut) {
  writeLog("");
  EXPECT_EQ(0, chartOf(bookOf(kMar30, kMar30 + 2), 1).count);

  writeLog(line(kDoc, kMar30 + 2, 600));
  const Chart chart = chartOf(bookOf(kMar30, kMar30 + 3), 1);
  ASSERT_EQ(2, chart.count);
  EXPECT_STREQ("1", chart.labels[0]);
  EXPECT_EQ(10u, chart.minutes[0]);
  EXPECT_EQ(0u, chart.minutes[1]);
}

TEST_F(BookStatsModelTest, ScanCountsOnlyThisDocumentsDatedSessions) {
  std::string upper = kDoc;
  for (char& c : upper) c = static_cast<char>(toupper(c));
  writeLog(line(kOtherDoc, kMar30, 999) + line(upper.c_str(), kMar30, 100) + line(kDoc, NO_DAY, 500) +
           line(kDoc, kMar30, 20) + line(kDoc, kMar30 - 1, 7) + line(kDoc, kMar30 + kMaxDailyDays, 7));
  uint32_t seconds[kMaxDailyDays];
  ASSERT_TRUE(scanDays(kDoc, 5, kMar30, seconds));
  EXPECT_EQ(120u, seconds[0]);
  for (int i = 1; i < kMaxDailyDays; i++) EXPECT_EQ(0u, seconds[i]) << i;
}

TEST_F(BookStatsModelTest, ScanStopsAtTheLocalSessionCount) {
  writeLog(line(kDoc, kMar30, 60) + line(kDoc, kMar30, 60) + line(kDoc, kMar30, 4000));
  uint32_t seconds[kMaxDailyDays];
  ASSERT_TRUE(scanDays(kDoc, 2, kMar30, seconds));
  EXPECT_EQ(120u, seconds[0]);
}

TEST_F(BookStatsModelTest, MissingLogReadsEmptyAndUnopenableLogUsesTheWeeks) {
  uint32_t seconds[kMaxDailyDays];
  EXPECT_TRUE(scanDays(kDoc, 1, kMar30, seconds));
  EXPECT_EQ(0u, seconds[0]);

  fake::files[SessionLogReader::LOG_PATH] = nullptr;  // exists, but open() gives a closed file
  EXPECT_FALSE(scanDays(kDoc, 1, kMar30, seconds));
  const Chart chart = chartOf(bookOf(kMar30, kMar30), 1);
  EXPECT_FALSE(chart.daily);
  EXPECT_EQ(2, chart.count);
}

TEST_F(BookStatsModelTest, ServerDaysCountByTheLargerPerDay) {
  writeLog(line(kDoc, kMar30 + 1, 600) + line(kDoc, kMar30 + 2, 60));
  // The server has less for day 1, more for day 2, and days only another reader read.
  const auto days = serverDays({{kMar30, 180}, {kMar30 + 1, 300}, {kMar30 + 2, 900}, {kMar30 + 4, 120}, {-1, 50}});
  const Chart chart = chartOf(bookOf(kMar30 + 1, kMar30 + 2), 2, days.get());
  ASSERT_EQ(5, chart.count);
  const uint32_t minutes[] = {3, 10, 15, 0, 2};
  for (int i = 0; i < 5; i++) EXPECT_EQ(minutes[i], chart.minutes[i]) << i;
}

TEST_F(BookStatsModelTest, ReadingDaysIgnoreEmptyServerDays) {
  const auto days = serverDays({{kMar30 - 20, 0}, {kMar30 + 30, 60}});
  const DayRange range = readingDays(bookOf(kMar30, kMar30 + 1), days.get());
  EXPECT_EQ(kMar30, range.first);
  EXPECT_EQ(kMar30 + 30, range.last);
  EXPECT_FALSE(isDaily(range));
}

TEST_F(BookStatsModelTest, LaterFinishOnAnotherReaderMakesALongBook) {
  writeLog(line(kDoc, kMar30, 600));
  StatsCache::Book book = bookOf(kMar30, kMar30 + 2);
  book.finishDay = kMar30 + 39;  // from the server, whose days are not cached
  EXPECT_FALSE(chartOf(book, 1).daily);
  book.finishDay = kMar30 + 1;
  EXPECT_EQ(kMar30 + 2, readingDays(book, nullptr).last);
}

TEST_F(BookStatsModelTest, HeadShowsTitleAuthorAndProgress) {
  StatsCache::Book book = bookOf(kMar30, kMar30);
  book.lastToBp = 9750;
  Head head{};
  buildHead(book, false, "Frank Herbert", head);
  EXPECT_STREQ("Dune", head.title);
  EXPECT_STREQ("Frank Herbert", head.author);
  EXPECT_EQ(97, head.percent);
  buildHead(book, true, "", head);
  EXPECT_STREQ("", head.author);
  EXPECT_EQ(100, head.percent);
  book.lastToBp = 20000;
  buildHead(book, false, nullptr, head);
  EXPECT_EQ(100, head.percent);
  EXPECT_STREQ("", head.author);
}

TEST_F(BookStatsModelTest, HeadNeverShowsTheDocumentHash) {
  StatsCache::Book book = bookOf(kMar30, kMar30);
  book.title[0] = '\0';
  Head head{};
  buildHead(book, false, "", head);
  EXPECT_STREQ("Untitled book", head.title);
}

TEST_F(BookStatsModelTest, LongAuthorIsCutBetweenCharacters) {
  std::string author = "a";
  for (int i = 0; i < 100; i++) author += "\xC3\xA9";
  Head head{};
  buildHead(bookOf(kMar30, kMar30), false, author.c_str(), head);
  const size_t length = strlen(head.author);
  EXPECT_EQ(kAuthorBytes - 1, length);  // "a" and 47 whole characters
  EXPECT_EQ(author.substr(0, length), head.author);
}

TEST_F(BookStatsModelTest, SixRowsWithDashesForUnknownValues) {
  finished::BookStatsRows rows;
  finished::buildBookStats(bookOf(NO_DAY, NO_DAY), true, rows);
  const char* labels[] = {"Started", "Finished", "Days to Finish", "Reading Time", "Sessions", "Avg Session"};
  const char* values[] = {"--", "--", "--", "0m", "0", "--"};
  ASSERT_EQ(6, rows.count);
  for (int i = 0; i < 6; i++) {
    EXPECT_STREQ(labels[i], rows.rows[i].label);
    EXPECT_STREQ(values[i], rows.rows[i].value) << labels[i];
    EXPECT_FALSE(rows.rows[i].valueBelow) << labels[i];
  }
}

TEST_F(BookStatsModelTest, ProgressBarFillsItsShare) {
  static_assert(BarChart::progressFill(0, 200) == 0, "empty");
  static_assert(BarChart::progressFill(1, 50) == 1, "some progress is visible");
  static_assert(BarChart::progressFill(50, 200) == 100, "half");
  static_assert(BarChart::progressFill(100, 200) == 200, "full");

  GfxRenderer renderer;
  BarChart::drawProgress(renderer, 20, 100, 440, 20, 97);
  ASSERT_EQ(1u, renderer.outlines.size());
  ASSERT_EQ(1u, renderer.fills.size());
  const auto outline = renderer.outlines[0];
  EXPECT_EQ(20, outline.x);
  EXPECT_LT(outline.width, 440);
  EXPECT_EQ((outline.width - 4) * 97 / 100, renderer.fills[0].width);
  ASSERT_EQ(1u, renderer.texts.size());
  EXPECT_EQ("97%", renderer.texts[0]);
  EXPECT_EQ(460, renderer.textRights[0]);  // inside the box, right of the bar
  EXPECT_GT(460 - 3 * GfxRenderer::kCharWidth, outline.x + outline.width);
}

}  // namespace
