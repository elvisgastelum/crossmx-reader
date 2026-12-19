#include <gtest/gtest.h>

#include "EdgeSlide.h"

namespace {
constexpr int SCREEN_W = 480;
constexpr int SCREEN_H = 800;

// Constant-expression use.
static_assert(classifyEdgeSlide(10, 400, 10, 300, 480, 800).edge == EdgeSlideEdge::Left,
              "classifyEdgeSlide must be constexpr");
}  // namespace

TEST(EdgeSlide, LeftBandUpIsPositive) {
  const EdgeSlide s = classifyEdgeSlide(10, 400, 10, 300, SCREEN_W, SCREEN_H);
  EXPECT_EQ(s.edge, EdgeSlideEdge::Left);
  EXPECT_EQ(s.deltaPercent, 12);
}

TEST(EdgeSlide, RightBandDownIsNegative) {
  const EdgeSlide s = classifyEdgeSlide(470, 300, 470, 400, SCREEN_W, SCREEN_H);
  EXPECT_EQ(s.edge, EdgeSlideEdge::Right);
  EXPECT_EQ(s.deltaPercent, -12);
}

TEST(EdgeSlide, LeftBandBoundary) {
  EXPECT_EQ(classifyEdgeSlide(38, 400, 38, 300, SCREEN_W, SCREEN_H).edge, EdgeSlideEdge::Left);
  EXPECT_EQ(classifyEdgeSlide(39, 400, 39, 300, SCREEN_W, SCREEN_H).edge, EdgeSlideEdge::None);
}

TEST(EdgeSlide, RightBandBoundary) {
  EXPECT_EQ(classifyEdgeSlide(441, 400, 441, 300, SCREEN_W, SCREEN_H).edge, EdgeSlideEdge::Right);
  EXPECT_EQ(classifyEdgeSlide(440, 400, 440, 300, SCREEN_W, SCREEN_H).edge, EdgeSlideEdge::None);
}

TEST(EdgeSlide, MidScreenVerticalIsNone) {
  const EdgeSlide s = classifyEdgeSlide(240, 400, 240, 200, SCREEN_W, SCREEN_H);
  EXPECT_EQ(s.edge, EdgeSlideEdge::None);
  EXPECT_EQ(s.deltaPercent, 0);
}

TEST(EdgeSlide, ClaimThreshold) {
  const EdgeSlide below = classifyEdgeSlide(10, 400, 10, 369, SCREEN_W, SCREEN_H);  // dy=31
  EXPECT_EQ(below.edge, EdgeSlideEdge::None);
  EXPECT_EQ(below.deltaPercent, 0);

  const EdgeSlide at = classifyEdgeSlide(10, 400, 10, 368, SCREEN_W, SCREEN_H);  // dy=32
  EXPECT_EQ(at.edge, EdgeSlideEdge::Left);
  EXPECT_EQ(at.deltaPercent, 4);
}

TEST(EdgeSlide, HorizontalSwipeIsNotClaimed) {
  // Back swipe: mostly horizontal.
  const EdgeSlide s = classifyEdgeSlide(10, 400, 210, 360, SCREEN_W, SCREEN_H);
  EXPECT_EQ(s.edge, EdgeSlideEdge::None);
  EXPECT_EQ(s.deltaPercent, 0);
}

TEST(EdgeSlide, HorizontalSwipeFromRightBandIsNotClaimed) {
  EXPECT_EQ(classifyEdgeSlide(470, 400, 270, 360, SCREEN_W, SCREEN_H).edge, EdgeSlideEdge::None);
}

TEST(EdgeSlide, EqualDxDyIsNotClaimed) {
  EXPECT_EQ(classifyEdgeSlide(10, 400, 110, 300, SCREEN_W, SCREEN_H).edge, EdgeSlideEdge::None);
}

TEST(EdgeSlide, VerticalDominantWithDriftIsClaimed) {
  const EdgeSlide s = classifyEdgeSlide(10, 400, 60, 300, SCREEN_W, SCREEN_H);  // dx=50, dy=100
  EXPECT_EQ(s.edge, EdgeSlideEdge::Left);
  EXPECT_EQ(s.deltaPercent, 12);
}

TEST(EdgeSlide, CornerStartsStillClassify) {
  EXPECT_EQ(classifyEdgeSlide(10, 5, 10, 105, SCREEN_W, SCREEN_H).edge, EdgeSlideEdge::Left);
  EXPECT_EQ(classifyEdgeSlide(10, 795, 10, 695, SCREEN_W, SCREEN_H).edge, EdgeSlideEdge::Left);
}

TEST(EdgeSlide, LandscapeUsesWidthForBandAndHeightForTravel) {
  constexpr int w = 800;
  constexpr int h = 480;
  EXPECT_EQ(classifyEdgeSlide(63, 300, 63, 200, w, h).edge, EdgeSlideEdge::Left);
  EXPECT_EQ(classifyEdgeSlide(64, 300, 64, 200, w, h).edge, EdgeSlideEdge::None);
  EXPECT_EQ(classifyEdgeSlide(736, 300, 736, 200, w, h).edge, EdgeSlideEdge::Right);
  EXPECT_EQ(classifyEdgeSlide(735, 300, 735, 200, w, h).edge, EdgeSlideEdge::None);

  const EdgeSlide at = classifyEdgeSlide(10, 300, 10, 280, w, h);  // dy=20
  EXPECT_EQ(at.edge, EdgeSlideEdge::Left);
  EXPECT_EQ(at.deltaPercent, 4);
  EXPECT_EQ(classifyEdgeSlide(10, 300, 10, 281, w, h).edge, EdgeSlideEdge::None);  // dy=19
}

TEST(EdgeSlide, NonPositiveSizeIsNone) {
  const EdgeSlide zeroW = classifyEdgeSlide(0, 400, 0, 300, 0, SCREEN_H);
  EXPECT_EQ(zeroW.edge, EdgeSlideEdge::None);
  EXPECT_EQ(zeroW.deltaPercent, 0);

  const EdgeSlide zeroH = classifyEdgeSlide(10, 400, 10, 300, SCREEN_W, 0);
  EXPECT_EQ(zeroH.edge, EdgeSlideEdge::None);
  EXPECT_EQ(zeroH.deltaPercent, 0);

  EXPECT_EQ(classifyEdgeSlide(10, 400, 10, 300, -1, -1).edge, EdgeSlideEdge::None);
}
