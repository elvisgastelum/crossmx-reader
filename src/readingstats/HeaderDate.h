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

// The date shows only when the header setting is on, the clock is shown (clockDisplay::shown())
// and the theme actually set the clock text.
constexpr bool shouldShow(bool clockShowInHeader, bool clockShown, bool clockDrawn) {
  return clockShowInHeader && clockShown && clockDrawn;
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
