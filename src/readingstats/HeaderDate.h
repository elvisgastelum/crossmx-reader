#pragma once

#if CROSSMX_READING_STATS

#include <components/controls/header.h>

#include <cstddef>
#include <ctime>

#include "DateFormat.h"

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

// The long date of `date`, with a "~" in front when it is the estimate after a battery cut. False when the date
// is invalid or `size` is too small.
inline bool formatText(char* buf, size_t size, const struct tm& date, bool afterCut) {
  if (afterCut) {
    if (size < 2) return false;
    *buf++ = '~';
    --size;
  }
  return DateFormat::formatLongDate(buf, size, static_cast<uint16_t>(date.tm_year + 1900),
                                    static_cast<uint8_t>(date.tm_mon + 1), static_cast<uint8_t>(date.tm_mday));
}

// Draws the date on the status strip of `band`. Call right after fui::header().
void draw(freeink::ui::DrawTarget& target, const freeink::ui::Rect& band, const freeink::ui::HeaderStatusProps& status);

}  // namespace HeaderDate

#endif
