#pragma once

#include <GfxRenderer.h>

struct Rect {
  int x, y, width, height;
};

// The BaseTheme.h values PagedStatsView reads.
struct ThemeMetrics {
  int topPadding = 5;
  int headerHeight = 84;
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

 private:
  ThemeMetrics metrics;
};

struct StubGui {
  void drawHeader(GfxRenderer& renderer, Rect, const char* title) const { renderer.drawText(0, 0, 0, title); }
  void drawButtonHints(GfxRenderer& renderer, const char* a, const char* b, const char* c, const char* d) const {
    for (const char* label : {a, b, c, d}) renderer.drawText(0, 0, 0, label);
  }
};
inline const StubGui GUI;
