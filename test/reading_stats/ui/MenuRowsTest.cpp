#include <gtest/gtest.h>

#include "ReadingStatsMenuRows.h"

namespace {

using readingstats::MenuRow;
using readingstats::menuRowAt;
using readingstats::menuRowCount;

// Rhythm shows on every board: never synced, it explains what it is waiting for.
TEST(ReadingStatsMenuRows, ListsAllRowsInOrderOnEveryBoard) {
  ASSERT_EQ(menuRowCount(), 4);
  EXPECT_EQ(menuRowAt(0), MenuRow::ThisDevice);
  EXPECT_EQ(menuRowAt(1), MenuRow::AllDevices);
  EXPECT_EQ(menuRowAt(2), MenuRow::Rhythm);
  EXPECT_EQ(menuRowAt(3), MenuRow::FinishedBooks);
}

TEST(ReadingStatsMenuRows, PositionsOutsideTheListMapToCount) {
  EXPECT_EQ(menuRowAt(-1), MenuRow::Count);
  EXPECT_EQ(menuRowAt(4), MenuRow::Count);
}

}  // namespace
