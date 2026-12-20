#pragma once

#if CROSSMX_READING_STATS

#include <components/controls/header.h>

// Long date centered on the header status strip, between the SDK's clock
// (left) and battery (right). The SDK draws only one clock string, so the date
// is drawn after fui::header() returns.
namespace HeaderDate {

// Gap kept between the date and the clock or battery.
constexpr int kGap = 8;

// Strip geometry, in pixels: the clock occupies [.., clockEnd), the battery
// [batteryStart, ..).
struct StripLayout {
  int stripX;
  int stripWidth;
  int clockEnd;
  int batteryStart;
};

// The date shows when the header setting is on and the date is known (clockDisplay::dateShown()). While the
// hour is shown (clockDisplay::shown()) the theme must also have set the clock text; a hidden hour leaves
// the date alone on the strip (an X4 woken from a battery sleep, its time only estimated).
constexpr bool shouldShow(bool clockShowInHeader, bool dateShown, bool clockShown, bool clockDrawn) {
  return clockShowInHeader && dateShown && (clockDrawn || !clockShown);
}

// True when the date, centered on the strip, keeps kGap from clock and battery.
inline bool fitsCentered(const StripLayout& layout, int dateWidth) {
  const int start = layout.stripX + (layout.stripWidth - dateWidth) / 2;
  return start >= layout.clockEnd + kGap && start + dateWidth <= layout.batteryStart - kGap;
}

// Draws the date on the status strip of `band`. Call right after fui::header().
void draw(freeink::ui::DrawTarget& target, const freeink::ui::Rect& band, const freeink::ui::HeaderStatusProps& status);

}  // namespace HeaderDate

#endif
