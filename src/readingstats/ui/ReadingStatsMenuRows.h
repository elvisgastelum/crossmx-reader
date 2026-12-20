#pragma once

#if CROSSMX_READING_STATS
#include <cstdint>

namespace readingstats {

// Rows of the Reading Statistics menu, in display order.
enum class MenuRow : uint8_t { ThisDevice, AllDevices, Rhythm, FinishedBooks, Count };

// Every board lists every row: Rhythm explains itself while the time is not known.
constexpr int menuRowCount() { return static_cast<int>(MenuRow::Count); }

// The row shown at a list position, or Count when the position is outside the list.
constexpr MenuRow menuRowAt(const int position) {
  if (position < 0 || position >= menuRowCount()) return MenuRow::Count;
  return static_cast<MenuRow>(position);
}

}  // namespace readingstats
#endif
