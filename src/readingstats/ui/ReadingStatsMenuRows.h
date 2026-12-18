#pragma once

#if CROSSMX_READING_STATS
#include <cstdint>

namespace readingstats {

// Rows of the Reading Statistics menu, in display order.
enum class MenuRow : uint8_t { ThisDevice, AllDevices, Rhythm, FinishedBooks, Sleep, Count };

// Without a clock chip Rhythm has nothing to show, so the menu leaves it out.
constexpr int menuRowCount(const bool hasClockChip) {
  return static_cast<int>(MenuRow::Count) - (hasClockChip ? 0 : 1);
}

// The row shown at a list position, or Count when the position is outside the list.
constexpr MenuRow menuRowAt(int position, const bool hasClockChip) {
  if (position < 0 || position >= menuRowCount(hasClockChip)) return MenuRow::Count;
  if (!hasClockChip && position >= static_cast<int>(MenuRow::Rhythm)) ++position;
  return static_cast<MenuRow>(position);
}

}  // namespace readingstats
#endif
