#include <gtest/gtest.h>

#include "ReadingStatsMenuRows.h"

namespace {

using readingstats::MenuRow;
using readingstats::menuRowAt;
using readingstats::menuRowCount;

TEST(ReadingStatsMenuRows, WithClockListsAllRowsInOrder) {
  ASSERT_EQ(menuRowCount(true), 5);
  EXPECT_EQ(menuRowAt(0, true), MenuRow::ThisDevice);
  EXPECT_EQ(menuRowAt(1, true), MenuRow::AllDevices);
  EXPECT_EQ(menuRowAt(2, true), MenuRow::Rhythm);
  EXPECT_EQ(menuRowAt(3, true), MenuRow::FinishedBooks);
  EXPECT_EQ(menuRowAt(4, true), MenuRow::Sleep);
}

TEST(ReadingStatsMenuRows, WithoutClockHidesRhythmAndKeepsOrder) {
  ASSERT_EQ(menuRowCount(false), 4);
  EXPECT_EQ(menuRowAt(0, false), MenuRow::ThisDevice);
  EXPECT_EQ(menuRowAt(1, false), MenuRow::AllDevices);
  EXPECT_EQ(menuRowAt(2, false), MenuRow::FinishedBooks);
  EXPECT_EQ(menuRowAt(3, false), MenuRow::Sleep);
}

TEST(ReadingStatsMenuRows, PositionsOutsideTheListMapToCount) {
  EXPECT_EQ(menuRowAt(-1, true), MenuRow::Count);
  EXPECT_EQ(menuRowAt(5, true), MenuRow::Count);
  EXPECT_EQ(menuRowAt(4, false), MenuRow::Count);
}

}  // namespace
