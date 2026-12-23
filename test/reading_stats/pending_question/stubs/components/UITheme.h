// Host stub: the area beside the button hints, and the labels of the last hints drawn.
#pragma once
#include <GfxRenderer.h>

#include <string>
#include <vector>

struct Rect {
  int x, y, width, height;
};

class UITheme {
 public:
  static constexpr int HINTS = 40;
  static UITheme& getInstance() {
    static UITheme theme;
    return theme;
  }
  // Portrait has the button hints below, landscape beside.
  Rect getScreenSafeArea(const GfxRenderer& renderer, const bool hints, bool) const {
    const bool wide = renderer.getScreenWidth() > renderer.getScreenHeight();
    const int size = hints ? HINTS : 0;
    return {0, 0, renderer.getScreenWidth() - (wide ? size : 0), renderer.getScreenHeight() - (wide ? 0 : size)};
  }
  void drawButtonHints(GfxRenderer&, const char* a, const char* b, const char* c, const char* d) {
    hints = {a, b, c, d};
  }
  std::vector<std::string> hints;
};

#define GUI UITheme::getInstance()
