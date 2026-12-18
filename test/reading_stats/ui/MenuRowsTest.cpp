#include <gtest/gtest.h>

#include "ReadingStatsMenuRows.h"

namespace {

using readingstats::MenuRow;
using readingstats::menuRowAt;
using readingstats::menuRowCount;

TEST(ReadingStatsMenuRows, WithClockListsAllRowsInOrder) {
  ASSERT_EQ(menuRowCount(true), 4);
  EXPECT_EQ(menuRowAt(0, true), MenuRow::ThisDevice);
  EXPECT_EQ(menuRowAt(1, true), MenuRow::AllDevices);
  EXPECT_EQ(menuRowAt(2, true), MenuRow::Rhythm);
  EXPECT_EQ(menuRowAt(3, true), MenuRow::FinishedBooks);
}

TEST(ReadingStatsMenuRows, WithoutClockHidesRhythmAndKeepsOrder) {
  ASSERT_EQ(menuRowCount(false), 3);
  EXPECT_EQ(menuRowAt(0, false), MenuRow::ThisDevice);
  EXPECT_EQ(menuRowAt(1, false), MenuRow::AllDevices);
  EXPECT_EQ(menuRowAt(2, false), MenuRow::FinishedBooks);
}

TEST(ReadingStatsMenuRows, PositionsOutsideTheListMapToCount) {
  EXPECT_EQ(menuRowAt(-1, true), MenuRow::Count);
  EXPECT_EQ(menuRowAt(4, true), MenuRow::Count);
  EXPECT_EQ(menuRowAt(3, false), MenuRow::Count);
}

}  // namespace
