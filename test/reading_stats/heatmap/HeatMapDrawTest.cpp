#include <GfxRenderer.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <vector>

#include "readingstats/ui/HeatMap.h"

// What HeatMap::draw() paints, pinned for the areas the Full sleep page gives it: its fit() arguments at
// 480x800 and 800x480 (kHeatMaxCell 22, kHeatCellGap 4, margin width / 24).

namespace {

namespace HeatMap = readingstats::HeatMap;
using Fill = GfxRenderer::Fill;

constexpr int kDays = static_cast<int>(StatsMath::CALENDAR_DAYS);

struct SleepArea {
  int screenWidth, screenHeight;
  int width, height;  // left for the grid
  int pitch, cell;
};
constexpr SleepArea kSleepAreas[] = {
    {480, 800, 440, 190, 26, 22},  // enough height: the largest cell
    {480, 800, 440, 150, 21, 17},  // a page with a note and a long book block
    {800, 480, 734, 84, 12, 8},    // landscape leaves little height
    {800, 480, 734, 60, 0, 0},     // or none: no grid
};

// One day of each shade, repeating.
void fillDays(uint8_t (&calendar)[StatsMath::CALENDAR_DAYS], uint32_t (&seconds)[StatsMath::CALENDAR_DAYS]) {
  constexpr uint32_t kSeconds[] = {0, 5 * 60, 20 * 60, 50 * 60};
  for (int i = 0; i < kDays; i++) {
    seconds[i] = kSeconds[i % 4];
    calendar[i] = seconds[i] > 0 ? 1 : 0;
  }
}

std::vector<GfxRenderer::Shape> expected(const int x, const int y, const HeatMap::Grid& grid, const int cells) {
  std::vector<GfxRenderer::Shape> out;
  for (int i = 0; i < cells; i++) {
    const GfxRenderer::Box box{x + i / 7 * grid.pitch, y + i % 7 * grid.pitch, grid.cell, grid.cell};
    switch (i % 4) {
      case 0:
        out.push_back({box, Fill::Outline});
        break;
      case 1:
        out.push_back({box, Fill::Light});
        out.push_back({box, Fill::Outline});
        break;
      case 2:
        out.push_back({box, Fill::Dark});
        break;
      default:
        out.push_back({box, Fill::Black});
        break;
    }
  }
  return out;
}

void expectShapes(const std::vector<GfxRenderer::Shape>& want, const std::vector<GfxRenderer::Shape>& got) {
  ASSERT_EQ(want.size(), got.size());
  for (size_t i = 0; i < want.size(); i++) {
    EXPECT_EQ(want[i].x, got[i].x) << i;
    EXPECT_EQ(want[i].y, got[i].y) << i;
    EXPECT_EQ(want[i].width, got[i].width) << i;
    EXPECT_EQ(want[i].height, got[i].height) << i;
    EXPECT_EQ(want[i].fill, got[i].fill) << i;
  }
}

TEST(HeatMapDrawTest, SleepSizesKeepTheirGridAndCells) {
  uint8_t calendar[StatsMath::CALENDAR_DAYS];
  uint32_t seconds[StatsMath::CALENDAR_DAYS];
  fillDays(calendar, seconds);
  for (const SleepArea& area : kSleepAreas) {
    const HeatMap::Grid grid = HeatMap::fit(area.width, area.height, 22, 4);
    EXPECT_EQ(area.pitch, grid.pitch) << area.height;
    EXPECT_EQ(area.cell, grid.cell) << area.height;
    for (const int today : {-1, 80, 83}) {
      const int cells = grid.cell == 0 ? 0 : today < 0 ? kDays : today + 1;
      GfxRenderer renderer(area.screenWidth, area.screenHeight);
      HeatMap::draw(renderer, 20, 300, grid, calendar, seconds, today);
      expectShapes(expected(20, 300, grid, cells), renderer.shapes);
      EXPECT_TRUE(renderer.texts.empty());
    }
  }
}

}  // namespace
