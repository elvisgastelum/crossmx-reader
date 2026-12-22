#if CROSSMX_READING_STATS
#include "HeatMap.h"

#include <GfxRenderer.h>

namespace readingstats {
namespace HeatMap {

void drawCell(const GfxRenderer& renderer, const int x, const int y, const int cell, const Shade shade) {
  switch (shade) {
    case Shade::None:
      renderer.drawRect(x, y, cell, cell, true);
      break;
    case Shade::Light:
      renderer.fillRectDither(x, y, cell, cell, Color::LightGray);
      renderer.drawRect(x, y, cell, cell, true);
      break;
    case Shade::Medium:
      renderer.fillRectDither(x, y, cell, cell, Color::DarkGray);
      break;
    case Shade::Full:
      renderer.fillRect(x, y, cell, cell, true);
      break;
  }
}

void draw(const GfxRenderer& renderer, const int x, const int y, const Grid& grid, const uint8_t* calendar,
          const uint32_t* seconds, const int todayCell) {
  if (grid.cell == 0) return;
  for (int index = 0; index < static_cast<int>(StatsMath::CALENDAR_DAYS); ++index) {
    if (todayCell >= 0 && index > todayCell) break;  // after today
    drawCell(renderer, x + column(index) * grid.pitch, y + row(index) * grid.pitch, grid.cell,
             shadeFor(calendar[index] != 0, seconds[index]));
  }
}

}  // namespace HeatMap
}  // namespace readingstats
#endif
