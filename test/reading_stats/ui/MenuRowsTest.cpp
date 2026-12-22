#include <gtest/gtest.h>

#include "ReadingStatsMenuRows.h"

namespace {

using readingstats::MenuRow;
using readingstats::menuRowAt;
using readingstats::menuRowCount;
using readingstats::menuRowOpens;

// Rhythm shows on every board: never synced, it explains what it is waiting for.
TEST(ReadingStatsMenuRows, ListsAllRowsInOrderOnEveryBoard) {
  ASSERT_EQ(menuRowCount(), 3);
  EXPECT_EQ(menuRowAt(0), MenuRow::Timeline);
  EXPECT_EQ(menuRowAt(1), MenuRow::FinishedBooks);
  EXPECT_EQ(menuRowAt(2), MenuRow::Rhythm);
}

TEST(ReadingStatsMenuRows, PositionsOutsideTheListMapToCount) {
  EXPECT_EQ(menuRowAt(-1), MenuRow::Count);
  EXPECT_EQ(menuRowAt(3), MenuRow::Count);
}

// The Timeline screen does not exist yet.
TEST(ReadingStatsMenuRows, SelectOpensEveryRowWithAScreen) {
  EXPECT_FALSE(menuRowOpens(MenuRow::Timeline));
  EXPECT_TRUE(menuRowOpens(MenuRow::FinishedBooks));
  EXPECT_TRUE(menuRowOpens(MenuRow::Rhythm));
  EXPECT_FALSE(menuRowOpens(MenuRow::Count));
}

}  // namespace
