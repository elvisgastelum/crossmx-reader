#include <gtest/gtest.h>

#include <cstdint>

#include "RhythmModel.h"

using namespace readingstats;

namespace {

constexpr uint8_t kN = RhythmModel::kBuckets;

// Runs shares() and checks the sum is 100 whenever it returns true.
bool sharesOf(const uint32_t (&tod)[kN], uint8_t (&out)[kN]) {
  const bool ok = RhythmModel::shares(tod, out);
  if (ok) {
    EXPECT_EQ(100, out[0] + out[1] + out[2] + out[3]);
  }
  return ok;
}

TEST(RhythmModelTest, ExactSharesStayUnchanged) {
  const uint32_t tod[kN] = {14, 22, 52, 12};
  uint8_t out[kN];
  ASSERT_TRUE(sharesOf(tod, out));
  EXPECT_EQ(14, out[0]);
  EXPECT_EQ(22, out[1]);
  EXPECT_EQ(52, out[2]);
  EXPECT_EQ(12, out[3]);
}

TEST(RhythmModelTest, TiedRemaindersGoToTheEarlierBucket) {
  const uint32_t tod[kN] = {1, 1, 1, 0};
  uint8_t out[kN];
  ASSERT_TRUE(sharesOf(tod, out));
  EXPECT_EQ(34, out[0]);
  EXPECT_EQ(33, out[1]);
  EXPECT_EQ(33, out[2]);
  EXPECT_EQ(0, out[3]);
}

TEST(RhythmModelTest, NoTimeReturnsFalseAndZeroShares) {
  const uint32_t tod[kN] = {0, 0, 0, 0};
  uint8_t out[kN] = {9, 9, 9, 9};
  EXPECT_FALSE(RhythmModel::shares(tod, out));
  for (uint8_t i = 0; i < kN; ++i) EXPECT_EQ(0, out[i]);
}

TEST(RhythmModelTest, OneBucketTakesAll) {
  for (uint8_t b = 0; b < kN; ++b) {
    uint32_t tod[kN] = {0, 0, 0, 0};
    tod[b] = 12345;
    uint8_t out[kN];
    ASSERT_TRUE(sharesOf(tod, out));
    for (uint8_t i = 0; i < kN; ++i) EXPECT_EQ(i == b ? 100 : 0, out[i]) << "bucket " << int(b) << " share " << int(i);
  }
}

TEST(RhythmModelTest, VeryLargeValuesDoNotOverflow) {
  const uint32_t tod[kN] = {4000000000u, 4000000000u, 4000000000u, 4000000000u};
  uint8_t out[kN];
  ASSERT_TRUE(sharesOf(tod, out));
  for (uint8_t i = 0; i < kN; ++i) EXPECT_EQ(25, out[i]);
}

TEST(RhythmModelTest, UnevenLargeValuesSumTo100) {
  const uint32_t tod[kN] = {4000000000u, 3999999999u, 1u, 123456789u};
  uint8_t out[kN];
  ASSERT_TRUE(sharesOf(tod, out));
}

TEST(RhythmModelTest, HeadlineIsTheBucketWithMostTime) {
  const uint32_t tod[kN] = {14, 22, 52, 12};
  EXPECT_EQ(StatsMath::EVENING, RhythmModel::headline(tod));
}

TEST(RhythmModelTest, HeadlineTieGoesToTheEarlierBucket) {
  const uint32_t tod[kN] = {50, 0, 0, 50};
  EXPECT_EQ(StatsMath::MORNING, RhythmModel::headline(tod));
}

TEST(RhythmModelTest, HeadlineNightAlone) {
  const uint32_t tod[kN] = {0, 0, 0, 7};
  EXPECT_EQ(StatsMath::NIGHT, RhythmModel::headline(tod));
}

TEST(RhythmModelTest, HoursOfEachBucket) {
  struct Case {
    StatsMath::TimeOfDay bucket;
    uint8_t from;
    uint8_t to;
  };
  const Case cases[] = {{StatsMath::MORNING, 6, 12},
                        {StatsMath::AFTERNOON, 12, 18},
                        {StatsMath::EVENING, 18, 24},
                        {StatsMath::NIGHT, 0, 6}};
  for (const Case& c : cases) {
    uint8_t from = 99;
    uint8_t to = 99;
    RhythmModel::hours(c.bucket, from, to);
    EXPECT_EQ(c.from, from) << "bucket " << int(c.bucket);
    EXPECT_EQ(c.to, to) << "bucket " << int(c.bucket);
  }
}

TEST(RhythmModelTest, CalendarTodayWithoutDayIsMinusOne) {
  EXPECT_EQ(-1, RhythmModel::calendarToday(StatsMath::NO_DAY));
}

TEST(RhythmModelTest, CalendarTodayIsInTheLastWeekRow) {
  // Day 2 (2000-01-03) is a Monday: the first column of the last week.
  ASSERT_EQ(0, StatsMath::weekday(2));
  EXPECT_EQ(77, RhythmModel::calendarToday(2));
  ASSERT_EQ(6, StatsMath::weekday(8));
  EXPECT_EQ(83, RhythmModel::calendarToday(8));
}

}  // namespace
