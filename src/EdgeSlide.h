#pragma once

#include <cstdint>

enum class EdgeSlideEdge : uint8_t { None, Left, Right };

struct EdgeSlide {
  EdgeSlideEdge edge;
  int deltaPercent;  // Signed vertical travel as a percent of height; up is positive.
};

// Width of each edge band, as a percent of the width.
constexpr int EDGE_SLIDE_BAND_PERCENT = 8;
// Minimum vertical travel to claim the gesture, as a percent of the height.
constexpr int EDGE_SLIDE_CLAIM_PERCENT = 4;

namespace edge_slide_detail {
constexpr int absValue(int v) { return v < 0 ? -v : v; }
}  // namespace edge_slide_detail

// Coordinates are logical (already orientation-mapped by the caller).
// A start in the band inside a top or bottom corner still counts as an edge slide.
constexpr EdgeSlide classifyEdgeSlide(int startX, int startY, int curX, int curY, int w, int h) {
  if (w <= 0 || h <= 0) {
    return {EdgeSlideEdge::None, 0};
  }

  EdgeSlideEdge edge = EdgeSlideEdge::None;
  if (startX * 100 < EDGE_SLIDE_BAND_PERCENT * w) {
    edge = EdgeSlideEdge::Left;
  } else if ((w - 1 - startX) * 100 < EDGE_SLIDE_BAND_PERCENT * w) {
    edge = EdgeSlideEdge::Right;
  }
  if (edge == EdgeSlideEdge::None) {
    return {EdgeSlideEdge::None, 0};
  }

  const int dx = curX - startX;
  const int dy = startY - curY;
  const int absDx = edge_slide_detail::absValue(dx);
  const int absDy = edge_slide_detail::absValue(dy);

  // A mostly horizontal drag is left alone because it is the Back swipe.
  if (absDy * 100 < EDGE_SLIDE_CLAIM_PERCENT * h || absDy <= absDx) {
    return {EdgeSlideEdge::None, 0};
  }
  return {edge, dy * 100 / h};
}
