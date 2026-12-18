#include <I18n.h>
#include <gtest/gtest.h>

#include <memory>
#include <string>

#include "FakeState.h"
#include "readingstats/ui/SleepStyleBand.h"
#include "readingstats/ui/SleepStyleFull.h"

// applySleepDays(): the StatsSource figures replace the local ones on a dated
// Full page, with the formatting fillFullPage() uses.

namespace {

namespace SleepStats = readingstats::SleepStats;
using SleepStats::FullPage;

constexpr int32_t kToday = 9847;  // 2026-12-17, a Thursday

std::unique_ptr<StatsCache::Summary> sampleSummary() {
  auto s = std::make_unique<StatsCache::Summary>();
  s->sessions = 10;
  s->seconds = 3 * 3600;
  s->booksFinished = 2;
  s->firstDay = kToday - 2;
  s->lastDay = kToday;
  for (uint16_t i = 0; i < 3; i++) {
    s->days[i] = static_cast<uint16_t>(kToday - 2 + i);
    s->daySeconds[i] = 1800;
  }
  s->dayCount = 3;
  s->readingDays = 3;
  s->run = 3;
  s->longestRun = 3;
  return s;
}

std::unique_ptr<FullPage> fill(const StatsCache::Summary& summary, const bool hasClock) {
  auto page = std::make_unique<FullPage>();
  SleepStats::fillFullPage(summary, hasClock, kToday, nullptr, -1, *page);
  return page;
}

class SleepDaysTest : public ::testing::Test {
 protected:
  void SetUp() override {
    fake::resetAll();
    I18N.setLanguage(Language::EN);
  }
};

TEST_F(SleepDaysTest, OwnDaysLeaveEveryStringUnchanged) {
  const auto summary = sampleSummary();
  const auto page = fill(*summary, true);
  ASSERT_TRUE(page->dated);
  StatsMath::ScreenDays days;
  ASSERT_TRUE(summary->screenDays(true, kToday, days));
  const FullPage before = *page;
  readingstats::applySleepDays(days, *page);
  EXPECT_STREQ(before.todayValue, page->todayValue);
  EXPECT_STREQ(before.streakLine, page->streakLine);
  EXPECT_STREQ(before.boxes[0].value, page->boxes[0].value);
  EXPECT_STREQ(before.boxes[1].value, page->boxes[1].value);
  EXPECT_STREQ(before.todayLabel, page->todayLabel);
  EXPECT_EQ(before.boxCount, page->boxCount);
}

TEST_F(SleepDaysTest, OtherDaysReplaceTheFigures) {
  const auto summary = sampleSummary();
  const auto page = fill(*summary, true);
  ASSERT_TRUE(page->dated);
  StatsMath::ScreenDays days;
  days.todaySeconds = 25 * 60;
  days.sevenDayAvgSeconds = 3600;
  days.thisWeekSeconds = 2 * 3600 + 5 * 60;
  days.currentStreak = 12;
  readingstats::applySleepDays(days, *page);
  EXPECT_EQ("25m", std::string(page->todayValue));
  EXPECT_EQ("of reading \xc2\xb7 12-day streak", std::string(page->streakLine));
  EXPECT_EQ("1h 00m", std::string(page->boxes[0].value));
  EXPECT_EQ("2h 05m", std::string(page->boxes[1].value));
  EXPECT_STREQ(tr(STR_RS_AVG_7_DAY_SHORT), page->boxes[0].label);
  EXPECT_STREQ(tr(STR_RS_THIS_WEEK_SHORT), page->boxes[1].label);
  // The finished-books box is not a day figure.
  EXPECT_STREQ("2", page->boxes[2].value);
}

TEST_F(SleepDaysTest, BandTakesTodayAndStreakFromTheStatsSourceDays) {
  const auto summary = sampleSummary();
  auto scratch = std::make_unique<FullPage>();
  StatsMath::ScreenDays days;
  days.todaySeconds = 25 * 60;
  days.currentStreak = 12;
  readingstats::SleepBand band;
  readingstats::fillSleepBand(*summary, true, kToday, true, -1, *scratch, band, &days);
  ASSERT_EQ(2, band.cellCount);
  EXPECT_STREQ("25m", band.cells[0].value);
  EXPECT_STREQ("12", band.cells[1].value);
}

TEST_F(SleepDaysTest, BandWithoutAClockShowsNoDayFigures) {
  const auto summary = sampleSummary();
  auto scratch = std::make_unique<FullPage>();
  StatsMath::ScreenDays days;
  days.todaySeconds = 25 * 60;
  days.currentStreak = 12;
  readingstats::SleepBand band;
  readingstats::fillSleepBand(*summary, false, StatsMath::NO_DAY, true, -1, *scratch, band, &days);
  EXPECT_STREQ("", band.dateLine);
  EXPECT_EQ(0, band.cellCount);
  EXPECT_STREQ(tr(STR_SLEEPING), band.message);
}

TEST_F(SleepDaysTest, UndatedPageIsUntouched) {
  const auto summary = sampleSummary();
  const auto page = fill(*summary, false);
  ASSERT_FALSE(page->dated);
  const FullPage before = *page;
  StatsMath::ScreenDays days;
  days.todaySeconds = 3600;
  days.currentStreak = 5;
  readingstats::applySleepDays(days, *page);
  EXPECT_STREQ(before.todayValue, page->todayValue);
  EXPECT_STREQ(before.streakLine, page->streakLine);
  EXPECT_EQ(before.boxCount, page->boxCount);
  EXPECT_STREQ(before.boxes[0].value, page->boxes[0].value);
}

}  // namespace
