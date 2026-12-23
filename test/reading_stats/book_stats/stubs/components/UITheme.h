// Host stub: the metrics, header and button hints PagedStatsView uses.
#pragma once
#include <GfxRenderer.h>

struct Rect {
  int x, y, width, height;
};

struct ThemeMetrics {
  int topPadding = 5;
  int headerHeight = 45;
  int verticalSpacing = 10;
  int contentSidePadding = 20;
  int buttonHintsHeight = 40;
};

class UITheme {
 public:
  static UITheme& getInstance() {
    static UITheme theme;
    return theme;
  }
  const ThemeMetrics& getMetrics() const { return metrics; }
  void drawHeader(GfxRenderer& renderer, const Rect rect, const char* title) const {
    renderer.drawText(0, rect.x, rect.y, title);
  }
  void drawButtonHints(GfxRenderer&, const char*, const char*, const char*, const char*) const {}

 private:
  ThemeMetrics metrics;
};

#define GUI UITheme::getInstance()
