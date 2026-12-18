#if CROSSMX_READING_STATS
#include "HeatMap.h"

#include <GfxRenderer.h>

namespace readingstats {
namespace HeatMap {

void draw(const GfxRenderer& renderer, const int x, const int y, const Grid& grid, const uint8_t* calendar,
          const uint32_t* seconds, const int todayCell) {
  if (grid.cell == 0) return;
  const int cell = grid.cell;
  for (int index = 0; index < static_cast<int>(StatsMath::CALENDAR_DAYS); ++index) {
    if (todayCell >= 0 && index > todayCell) break;  // after today
    const int cx = x + column(index) * grid.pitch;
    const int cy = y + row(index) * grid.pitch;
    switch (shadeFor(calendar[index] != 0, seconds[index])) {
      case Shade::None:
        renderer.drawRect(cx, cy, cell, cell, true);
        break;
      case Shade::Light:
        renderer.fillRectDither(cx, cy, cell, cell, Color::LightGray);
        renderer.drawRect(cx, cy, cell, cell, true);
        break;
      case Shade::Medium:
        renderer.fillRectDither(cx, cy, cell, cell, Color::DarkGray);
        break;
      case Shade::Full:
        renderer.fillRect(cx, cy, cell, cell, true);
        break;
    }
  }
}

}  // namespace HeatMap
}  // namespace readingstats
#endif
