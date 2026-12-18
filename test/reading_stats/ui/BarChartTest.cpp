#include <gtest/gtest.h>

#include <cstdint>

#include "BarChart.h"

namespace {

using namespace readingstats::BarChart;

TEST(BarHeightTest, LargestValueFillsTheMaxHeight) { EXPECT_EQ(100, barHeight(80, 80, 100)); }

TEST(BarHeightTest, HalfTheLargestIsHalfTheHeight) { EXPECT_EQ(50, barHeight(40, 80, 100)); }

TEST(BarHeightTest, SmallNonZeroValueKeepsOnePixel) { EXPECT_EQ(1, barHeight(1, 100000, 100)); }

TEST(BarHeightTest, ZeroValueHasNoHeight) { EXPECT_EQ(0, barHeight(0, 80, 100)); }

TEST(BarHeightTest, AllZeroValuesHaveNoHeight) { EXPECT_EQ(0, barHeight(0, 0, 100)); }

TEST(BarHeightTest, MaxUint32ValuesDoNotOverflow) {
  EXPECT_EQ(100, barHeight(UINT32_MAX, UINT32_MAX, 100));
  EXPECT_EQ(49, barHeight(UINT32_MAX / 2, UINT32_MAX, 100));  // floor of 49.99
  EXPECT_EQ(99, barHeight(UINT32_MAX - 1, UINT32_MAX, 100));
}

TEST(LargestValueTest, NullOrEmptyIsZero) {
  const uint32_t values[] = {5};
  EXPECT_EQ(0u, largestValue(nullptr, 3));
  EXPECT_EQ(0u, largestValue(values, 0));
}

TEST(LargestValueTest, FindsTheMaximum) {
  const uint32_t values[] = {3, 9, 4};
  EXPECT_EQ(9u, largestValue(values, 3));
}

TEST(FillForTest, OnlyTodayIsSolid) {
  for (uint8_t i = 0; i < 7; ++i) {
    EXPECT_EQ(i == 4 ? Fill::Solid : Fill::Gray, fillFor(i, 4));
  }
}

TEST(FillForTest, NoTodayMeansEveryBarIsGray) {
  for (uint8_t i = 0; i < 7; ++i) EXPECT_EQ(Fill::Gray, fillFor(i, -1));
}

}  // namespace
