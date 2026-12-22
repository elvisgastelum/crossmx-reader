#pragma once

#if CROSSMX_READING_STATS
#include <algorithm>
#include <cstdint>

#include "readingstats/StatsMath.h"

class GfxRenderer;

// 12-week heat map of the Full sleep page and the statistics hub, shaded by minutes read per day. The
// pure parts are constexpr so host tests need no renderer.
namespace readingstats {
namespace HeatMap {

enum class Shade : uint8_t { None, Light, Medium, Full };

constexpr uint32_t kMediumSeconds = 15 * 60;
constexpr uint32_t kFullSeconds = 45 * 60;
constexpr int kMinCell = 6;  // a smaller cell is not worth drawing

// A day marked read with 0 seconds (overview days carry no seconds) is Light.
constexpr Shade shadeFor(const bool read, const uint32_t seconds) {
  if (!read && seconds == 0) return Shade::None;
  if (seconds >= kFullSeconds) return Shade::Full;
  if (seconds >= kMediumSeconds) return Shade::Medium;
  return Shade::Light;
}

// Position of a ScreenDays::calendar index: one column per week (oldest left),
// one row per weekday (Monday on top).
constexpr int column(const int index) { return index / 7; }
constexpr int row(const int index) { return index % 7; }

// Cell size and spacing; cell 0 means no grid fits.
struct Grid {
  int pitch = 0;
  int cell = 0;
};

constexpr Grid fit(const int width, const int height, const int maxCell, const int gap) {
  const int weeks = static_cast<int>(StatsMath::CALENDAR_WEEKS);
  const int pitch = std::min({maxCell + gap, width / weeks, height / 7});
  const int cell = pitch - gap;
  if (cell < kMinCell) return Grid{};
  return Grid{pitch, cell};
}

constexpr int gridWidth(const Grid& grid) {
  return grid.cell == 0 ? 0 : static_cast<int>(StatsMath::CALENDAR_WEEKS) * grid.pitch - (grid.pitch - grid.cell);
}
constexpr int gridHeight(const Grid& grid) { return grid.cell == 0 ? 0 : 7 * grid.pitch - (grid.pitch - grid.cell); }

// One square of the grid, also a swatch of the hub's legend.
void drawCell(const GfxRenderer& renderer, int x, int y, int cell, Shade shade);

// Draws the grid with its top-left corner at (x, y). calendar and seconds are
// the CALENDAR_DAYS cells of ScreenDays and StatsSource::View. Cells after
// todayCell (RhythmModel::calendarToday) stay blank; todayCell < 0 draws all.
void draw(const GfxRenderer& renderer, int x, int y, const Grid& grid, const uint8_t* calendar, const uint32_t* seconds,
          int todayCell);

}  // namespace HeatMap
}  // namespace readingstats
#endif
