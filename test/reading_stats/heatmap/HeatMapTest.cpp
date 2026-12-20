#include <gtest/gtest.h>

#include "readingstats/ui/HeatMap.h"
#include "readingstats/ui/RhythmModel.h"

// The pure parts of the 12-week heat map: shade per minutes read, where a
// calendar day sits, and the grid size that fits an area.

namespace {

namespace HeatMap = readingstats::HeatMap;
using HeatMap::Shade;

constexpr int32_t kToday = 9847;  // 2026-12-17, a Thursday

TEST(HeatMapTest, UnreadWithoutSecondsHasNoShade) { EXPECT_EQ(Shade::None, HeatMap::shadeFor(false, 0)); }

TEST(HeatMapTest, ReadDayWithoutSecondsIsLight) { EXPECT_EQ(Shade::Light, HeatMap::shadeFor(true, 0)); }

TEST(HeatMapTest, ShadeFollowsTheThresholds) {
  EXPECT_EQ(Shade::Light, HeatMap::shadeFor(true, 1));
  EXPECT_EQ(Shade::Light, HeatMap::shadeFor(true, 14 * 60 + 59));
  EXPECT_EQ(Shade::Medium, HeatMap::shadeFor(true, 15 * 60));
  EXPECT_EQ(Shade::Medium, HeatMap::shadeFor(true, 44 * 60 + 59));
  EXPECT_EQ(Shade::Full, HeatMap::shadeFor(true, 45 * 60));
  EXPECT_EQ(Shade::Full, HeatMap::shadeFor(true, 5 * 3600));
}

TEST(HeatMapTest, SecondsDecideEvenWhenTheDayIsNotMarkedRead) {
  EXPECT_EQ(Shade::Light, HeatMap::shadeFor(false, 60));
  EXPECT_EQ(Shade::Medium, HeatMap::shadeFor(false, 20 * 60));
  EXPECT_EQ(Shade::Full, HeatMap::shadeFor(false, 50 * 60));
}

TEST(HeatMapTest, DaysRunDownTheWeekAndWeeksLeftToRight) {
  EXPECT_EQ(0, HeatMap::column(0));
  EXPECT_EQ(0, HeatMap::row(0));
  EXPECT_EQ(0, HeatMap::column(6));
  EXPECT_EQ(6, HeatMap::row(6));
  EXPECT_EQ(1, HeatMap::column(7));
  EXPECT_EQ(0, HeatMap::row(7));
  EXPECT_EQ(11, HeatMap::column(83));
  EXPECT_EQ(6, HeatMap::row(83));
}

TEST(HeatMapTest, TodayLandsInTheLastColumnOnItsWeekday) {
  const int thursday = readingstats::RhythmModel::calendarToday(kToday);
  EXPECT_EQ(11, HeatMap::column(thursday));
  EXPECT_EQ(3, HeatMap::row(thursday));
  const int monday = readingstats::RhythmModel::calendarToday(kToday - 3);
  EXPECT_EQ(11, HeatMap::column(monday));
  EXPECT_EQ(0, HeatMap::row(monday));
  const int sunday = readingstats::RhythmModel::calendarToday(kToday + 3);
  EXPECT_EQ(11, HeatMap::column(sunday));
  EXPECT_EQ(6, HeatMap::row(sunday));
}

// The today marker follows the time state's day on every board: an estimated day is marked like a trusted one,
// and while never synced there is no day, so no marker and the grid draws every cell.
TEST(HeatMapTest, EstimatedTodayIsMarkedAndNeverSyncedHasNoMarker) {
  const int32_t estimated = StatsMath::today(1797000000);  // timeState::now().knownNow, Estimated
  ASSERT_NE(StatsMath::NO_DAY, estimated);
  const int marker = readingstats::RhythmModel::calendarToday(estimated);
  EXPECT_EQ(11, HeatMap::column(marker));
  EXPECT_EQ(StatsMath::weekday(estimated), HeatMap::row(marker));
  EXPECT_EQ(-1, readingstats::RhythmModel::calendarToday(StatsMath::today(0)));  // never synced: knownNow is 0
}

TEST(HeatMapTest, FitIsLimitedByTheLargestCell) {
  const HeatMap::Grid grid = HeatMap::fit(1000, 1000, 22, 4);
  EXPECT_EQ(26, grid.pitch);
  EXPECT_EQ(22, grid.cell);
  EXPECT_EQ(12 * 26 - 4, HeatMap::gridWidth(grid));
  EXPECT_EQ(7 * 26 - 4, HeatMap::gridHeight(grid));
}

TEST(HeatMapTest, FitIsLimitedByTheWidth) {
  const HeatMap::Grid grid = HeatMap::fit(12 * 15 + 5, 1000, 22, 4);
  EXPECT_EQ(15, grid.pitch);
  EXPECT_EQ(11, grid.cell);
}

TEST(HeatMapTest, FitIsLimitedByTheHeight) {
  const HeatMap::Grid grid = HeatMap::fit(1000, 7 * 12 + 3, 22, 4);
  EXPECT_EQ(12, grid.pitch);
  EXPECT_EQ(8, grid.cell);
}

TEST(HeatMapTest, TooSmallAreaGivesAnEmptyGrid) {
  const HeatMap::Grid grid = HeatMap::fit(12 * 9, 1000, 22, 4);  // cell 5
  EXPECT_EQ(0, grid.cell);
  EXPECT_EQ(0, HeatMap::gridWidth(grid));
  EXPECT_EQ(0, HeatMap::gridHeight(grid));
  EXPECT_EQ(0, HeatMap::fit(0, 0, 22, 4).cell);
}

TEST(HeatMapTest, SmallestCellStillFits) {
  const HeatMap::Grid grid = HeatMap::fit(12 * 10, 1000, 22, 4);  // cell 6
  EXPECT_EQ(6, grid.cell);
}

}  // namespace
