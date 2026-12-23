// Host stub: classic metrics of a 480x800 or 800x480 screen, and the button hints as last drawn.
#pragma once
#include <GfxRenderer.h>

#include <string>

struct Rect {
  int x, y, width, height;
};

struct ThemeMetrics {
  int verticalSpacing = 10;
  int contentSidePadding = 20;
};

class UITheme {
 public:
  static UITheme& getInstance() {
    static UITheme theme;
    return theme;
  }
  std::string select, up, down;

  const ThemeMetrics& getMetrics() const { return metrics; }
  Rect getHeaderRect(const GfxRenderer& renderer, bool) const { return {0, 5, renderer.getScreenWidth(), 84}; }
  Rect getScreenSafeArea(const GfxRenderer& renderer, bool) const {
    const bool wide = renderer.getScreenWidth() > renderer.getScreenHeight();
    return {9, 9, renderer.getScreenWidth() - 18 - (wide ? 40 : 0), renderer.getScreenHeight() - 18 - (wide ? 0 : 40)};
  }
  void drawHeader(const GfxRenderer& renderer, const Rect rect, const char* title, const char* subtitle) const {
    renderer.drawText(UI_12_FONT_ID, rect.x, rect.y, title);
    renderer.drawText(SMALL_FONT_ID, rect.x + 300, rect.y, subtitle);
  }
  void drawButtonHints(GfxRenderer&, const char*, const char* confirm, const char* previous, const char* next) {
    select = confirm;
    up = previous;
    down = next;
  }

 private:
  ThemeMetrics metrics;
};

#define GUI UITheme::getInstance()
