#pragma once

#include <EpdFont.h>
#include <HalDisplay.h>

#include <string>
#include <vector>

struct EpdFontFamily {
  enum Style { REGULAR = 0, BOLD = 1 };
};

// Measures with the real UI fonts and records the text of the current frame.
class GfxRenderer {
 public:
  int width = 480;
  int height = 800;
  mutable std::vector<std::string> frame;
  int frames = 0;

  int getScreenWidth() const { return width; }
  int getScreenHeight() const { return height; }
  int getLineHeight(int fontId) const;
  int getTextWidth(int fontId, const char* text, EpdFontFamily::Style style = EpdFontFamily::REGULAR) const;
  std::string truncatedText(int, const char* text, int, EpdFontFamily::Style = EpdFontFamily::REGULAR) const {
    return text;  // RhythmLabelFitTest checks that no label needs cutting
  }
  void clearScreen() { frame.clear(); }
  void drawText(int, int, int, const char* text, bool = true, EpdFontFamily::Style = EpdFontFamily::REGULAR) const {
    if (*text != '\0') frame.emplace_back(text);
  }
  void displayBuffer(HalDisplay::RefreshMode) { ++frames; }
};
