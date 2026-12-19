#include <gtest/gtest.h>

#include "EdgeLightSlide.h"

namespace {
static_assert(edgeSlideWarmth(50, 10) == 60, "edgeSlideWarmth must be constexpr");
static_assert(edgeSlideBrightness(50, 10, 50, true).percent == 60, "edgeSlideBrightness must be constexpr");
}  // namespace

TEST(EdgeLightSlide, WarmthIsStartPlusDelta) {
  EXPECT_EQ(edgeSlideWarmth(40, 15), 55);
  EXPECT_EQ(edgeSlideWarmth(40, -15), 25);
}

TEST(EdgeLightSlide, WarmthClampsToRange) {
  EXPECT_EQ(edgeSlideWarmth(90, 30), 100);
  EXPECT_EQ(edgeSlideWarmth(10, -30), 0);
}

TEST(EdgeLightSlide, BrightnessIsStartPlusDeltaAndLit) {
  const EdgeLightLevel up = edgeSlideBrightness(40, 15, 40, true);
  EXPECT_EQ(up.percent, 55);
  EXPECT_TRUE(up.on);
  const EdgeLightLevel down = edgeSlideBrightness(40, -15, 40, true);
  EXPECT_EQ(down.percent, 25);
  EXPECT_TRUE(down.on);
}

TEST(EdgeLightSlide, BrightnessClampsAtFull) {
  const EdgeLightLevel level = edgeSlideBrightness(90, 30, 90, true);
  EXPECT_EQ(level.percent, 100);
  EXPECT_TRUE(level.on);
}

TEST(EdgeLightSlide, ReachingZeroTurnsOffAndKeepsLastLitLevel) {
  const EdgeLightLevel exact = edgeSlideBrightness(20, -20, 7, true);
  EXPECT_FALSE(exact.on);
  EXPECT_EQ(exact.percent, 7);
  const EdgeLightLevel past = edgeSlideBrightness(20, -45, 3, true);
  EXPECT_FALSE(past.on);
  EXPECT_EQ(past.percent, 3);
}

TEST(EdgeLightSlide, MovingBackUpFromZeroTurnsOn) {
  const EdgeLightLevel level = edgeSlideBrightness(20, -15, 3, true);
  EXPECT_TRUE(level.on);
  EXPECT_EQ(level.percent, 5);
}

TEST(EdgeLightSlide, WithoutTurnOffBrightnessStopsAtTheFloor) {
  const EdgeLightLevel level = edgeSlideBrightness(20, -45, 3, false);
  EXPECT_TRUE(level.on);
  EXPECT_EQ(level.percent, LIGHT_MIN_BRIGHTNESS);
}
