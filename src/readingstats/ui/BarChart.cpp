#if CROSSMX_READING_STATS
#include "BarChart.h"

#include <GfxRenderer.h>

#include <algorithm>
#include <cstdio>

#include "fontIds.h"

namespace readingstats {
namespace BarChart {

namespace {
constexpr int kBandGap = 4;        // between the value or label band and the bars
constexpr int kProgressGap = 8;    // between a progress bar and its percent
constexpr int kProgressInset = 2;  // between a progress bar's outline and its fill

// DarkGray dithers as a 50% checkerboard; LightGray is only 25% black.
constexpr Color kGrayFill = Color::DarkGray;

void drawCentered(const GfxRenderer& renderer, const int centerX, const int y, const char* text) {
  const int width = renderer.getTextWidth(SMALL_FONT_ID, text);
  renderer.drawText(SMALL_FONT_ID, centerX - width / 2, y, text);
}
}  // namespace

void draw(GfxRenderer& renderer, const int x, const int y, const int width, const int height,
          const BarChartData& data) {
  if (data.count == 0 || data.values == nullptr || width <= 0 || height <= 0) return;

  const int lineHeight = renderer.getLineHeight(SMALL_FONT_ID);
  const int topBand = data.showValues ? lineHeight + kBandGap : 0;
  const int bottomBand = data.labels != nullptr ? lineHeight + kBandGap : 0;
  const int barArea = height - topBand - bottomBand;
  if (barArea <= 0) return;

  const int baseline = y + topBand + barArea;
  const int slot = width / data.count;
  const int barWidth = std::max(1, slot * 2 / 3);
  const uint32_t largest = largestValue(data.values, data.count);

  for (uint8_t i = 0; i < data.count; ++i) {
    const int slotX = x + i * slot;
    const int barX = slotX + (slot - barWidth) / 2;
    const int barH = barHeight(data.values[i], largest, barArea);
    const int barY = baseline - barH;

    if (barH > 0) {
      if (fillFor(i, data.todayIndex) == Fill::Solid) {
        renderer.fillRect(barX, barY, barWidth, barH, true);
      } else {
        renderer.fillRectDither(barX, barY, barWidth, barH, kGrayFill);
      }
    }

    if (data.showValues) {
      char buf[12];
      snprintf(buf, sizeof(buf), "%lu", static_cast<unsigned long>(data.values[i]));
      drawCentered(renderer, slotX + slot / 2, barY - lineHeight, buf);
    }
    if (data.labels != nullptr && data.labels[i] != nullptr) {
      drawCentered(renderer, slotX + slot / 2, y + height - lineHeight, data.labels[i]);
    }
  }
}

void drawProgress(GfxRenderer& renderer, const int x, const int y, const int width, const int height,
                  const uint8_t percent) {
  // The widest text sets the bar's end, so bars line up whatever they show.
  const int barWidth = width - renderer.getTextWidth(SMALL_FONT_ID, "100%") - kProgressGap;
  if (barWidth <= 2 * kProgressInset || height <= 2 * kProgressInset) return;

  renderer.drawRect(x, y, barWidth, height, true);
  const int filled = progressFill(percent, barWidth - 2 * kProgressInset);
  if (filled > 0) {
    renderer.fillRect(x + kProgressInset, y + kProgressInset, filled, height - 2 * kProgressInset, true);
  }
  char buf[8];
  snprintf(buf, sizeof(buf), "%u%%", static_cast<unsigned>(percent));
  renderer.drawText(SMALL_FONT_ID, x + width - renderer.getTextWidth(SMALL_FONT_ID, buf),
                    y + (height - renderer.getLineHeight(SMALL_FONT_ID)) / 2, buf);
}

}  // namespace BarChart
}  // namespace readingstats
#endif
