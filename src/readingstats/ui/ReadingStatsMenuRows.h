#pragma once

#if CROSSMX_READING_STATS
#include <cstdint>

namespace readingstats {

// Rows of the statistics hub, in display order.
enum class MenuRow : uint8_t { Timeline, FinishedBooks, Rhythm, Count };

// Every board lists every row: Rhythm explains itself while the time is not known.
constexpr int menuRowCount() { return static_cast<int>(MenuRow::Count); }

// The row shown at a list position, or Count when the position is outside the list.
constexpr MenuRow menuRowAt(const int position) {
  if (position < 0 || position >= menuRowCount()) return MenuRow::Count;
  return static_cast<MenuRow>(position);
}

// True when Select opens a screen from the row. The Timeline screen does not exist yet.
constexpr bool menuRowOpens(const MenuRow row) { return row == MenuRow::FinishedBooks || row == MenuRow::Rhythm; }

}  // namespace readingstats
#endif
