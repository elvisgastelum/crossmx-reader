// Host stub: records what Book Stats draws. Every character is 8 px wide.
#pragma once
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

struct EpdFontFamily {
  enum Style { REGULAR, BOLD };
};
enum Color { White, LightGray, DarkGray, Black };
enum class DitherMode { Replace };

class GfxRenderer {
 public:
  struct Box {
    int x, y, width, height;
  };
  static constexpr int kCharWidth = 8;
  static constexpr int kLineHeight = 20;

  mutable std::vector<std::string> texts;
  mutable std::vector<int> textRights;  // right edge of each text
  mutable std::vector<Box> outlines;
  mutable std::vector<Box> fills;

  int getScreenWidth() const { return 480; }
  int getScreenHeight() const { return 800; }
  int getLineHeight(int) const { return kLineHeight; }
  int getTextWidth(int, const char* text, EpdFontFamily::Style = EpdFontFamily::REGULAR) const {
    return kCharWidth * static_cast<int>(std::strlen(text));
  }
  std::string truncatedText(int, const char* text, const int maxWidth,
                            EpdFontFamily::Style = EpdFontFamily::REGULAR) const {
    return std::string(text).substr(0, maxWidth / kCharWidth) + "\xe2\x80\xa6";
  }
  void drawText(int font, const int x, int, const char* text, bool = true,
                EpdFontFamily::Style = EpdFontFamily::REGULAR) const {
    texts.push_back(text);
    textRights.push_back(x + getTextWidth(font, text));
  }
  void drawRect(const int x, const int y, const int w, const int h, bool = true) const {
    outlines.push_back({x, y, w, h});
  }
  void fillRect(const int x, const int y, const int w, const int h, bool = true) const {
    fills.push_back({x, y, w, h});
  }
  void fillRectDither(const int x, const int y, const int w, const int h, Color,
                      DitherMode = DitherMode::Replace) const {
    fills.push_back({x, y, w, h});
  }
  void clearScreen() {}
  template <typename Mode>
  void displayBuffer(Mode) {}
};
