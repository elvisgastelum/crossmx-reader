#if CROSSMX_READING_STATS

#include "HeaderDate.h"

#include <ctime>

#include "ClockDisplay.h"
#include "CrossPointSettings.h"
#include "DateFormat.h"

namespace fui = freeink::ui;

namespace HeaderDate {

void draw(fui::DrawTarget& target, const fui::Rect& band, const fui::HeaderStatusProps& status) {
  if (!shouldShow(SETTINGS.clockShowInHeader, clockDisplay::shown(), status.clockText != nullptr)) return;

  struct tm tm{};
  if (!clockDisplay::localTime(tm)) return;
  char date[48];
  if (!DateFormat::formatLongDate(date, sizeof(date), static_cast<uint16_t>(tm.tm_year + 1900),
                                  static_cast<uint8_t>(tm.tm_mon + 1), static_cast<uint8_t>(tm.tm_mday))) {
    return;
  }

  // Copies fui::header()'s clock and battery placement (header.h:126-139,
  // 284-291) for the layout applyHeaderStatus sets: clock left, battery right,
  // explicit inset. Recheck on SDK bumps; skip any other layout.
  if (status.clockCentered || status.batteryLeft || status.edgeInset < 0) return;
  const fui::TextStyle& style = status.battery.text;
  const int inset = status.edgeInset;
  const int clockWidth = target.measureText(style.font, status.clockText, style).width;
  int batteryReserve = 0;
  if (status.showBattery) {
    batteryReserve = status.battery.glyphWidth + 2;
    if (status.battery.label) {
      batteryReserve += status.battery.gap + target.measureText(style.font, status.battery.label, style).width;
    }
  }
  const int dateWidth = target.measureText(style.font, date, style).width;
  const StripLayout layout{band.x, band.width, band.x + inset + clockWidth, band.right() - inset - batteryReserve};
  if (!fitsCentered(layout, dateWidth)) return;

  // Share the clock's baseline: center its ink on the strip.
  const fui::Rect ink = target.inkBounds(style.font, status.clockText, style);
  const int y = band.y + (status.stripHeight - ink.height) / 2 - ink.y;
  const int x = band.x + (band.width - dateWidth) / 2;
  target.text(fui::Rect{static_cast<int16_t>(x), static_cast<int16_t>(y), static_cast<int16_t>(dateWidth),
                        target.lineHeight(style.font)},
              date, style);
}

}  // namespace HeaderDate

#endif
