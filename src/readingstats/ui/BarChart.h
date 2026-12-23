#pragma once

#if CROSSMX_READING_STATS
#include <cstdint>

class GfxRenderer;

namespace readingstats {

// One bar chart. The caller owns both arrays; they must outlive every draw().
struct BarChartData {
  const uint32_t* values = nullptr;
  const char* const* labels = nullptr;  // one label per bar, or nullptr for none
  uint8_t count = 0;
  int8_t todayIndex = -1;  // the bar drawn solid black; -1 when no bar is today
  bool showValues = true;  // print each value above its bar; needs slots wider than the numbers
};

namespace BarChart {

enum class Fill : uint8_t { Solid, Gray };

// Solid black means today only; every other bar uses the one gray pattern.
constexpr Fill fillFor(const uint8_t index, const int8_t todayIndex) {
  return todayIndex >= 0 && index == static_cast<uint8_t>(todayIndex) ? Fill::Solid : Fill::Gray;
}

constexpr uint32_t largestValue(const uint32_t* values, const uint8_t count) {
  uint32_t largest = 0;
  for (uint8_t i = 0; values && i < count; ++i) {
    if (values[i] > largest) largest = values[i];
  }
  return largest;
}

// Bars scale to the largest value, which fills maxHeight. A non-zero value
// keeps at least 1 px so it never reads as zero.
constexpr int barHeight(const uint32_t value, const uint32_t largest, const int maxHeight) {
  if (value == 0 || largest == 0 || maxHeight <= 0) return 0;
  if (value >= largest) return maxHeight;
  const uint64_t scaled = static_cast<uint64_t>(value) * static_cast<uint64_t>(maxHeight) / largest;
  return scaled == 0 ? 1 : static_cast<int>(scaled);
}

// Filled pixels of a progress bar with room for width pixels. Any progress above
// zero keeps at least 1 px.
constexpr int progressFill(const uint8_t percent, const int width) {
  if (percent == 0 || width <= 0) return 0;
  if (percent >= 100) return width;
  const int filled = width * percent / 100;
  return filled == 0 ? 1 : filled;
}

// Draws the chart inside the box: values on top, bars, labels at the bottom.
// Uses stack buffers only, so it is safe on every repaint.
void draw(GfxRenderer& renderer, int x, int y, int width, int height, const BarChartData& data);

// An outlined bar filled to percent, with the percent text to its right, all
// inside the box.
void drawProgress(GfxRenderer& renderer, int x, int y, int width, int height, uint8_t percent);

}  // namespace BarChart
}  // namespace readingstats
#endif
