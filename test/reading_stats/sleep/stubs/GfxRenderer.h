// Host stand-in for GfxRenderer: measures with the built-in fonts of main.cpp and records what is drawn.
#pragma once
#include <EpdFont.h>
#include <EpdFontFamily.h>

#include <algorithm>
#include <string>
#include <vector>

#include "builtinFonts/notosans_18_bold.h"
#include "builtinFonts/notosans_18_regular.h"
#include "builtinFonts/ubuntu_10_bold.h"
#include "builtinFonts/ubuntu_10_regular.h"
#include "builtinFonts/ubuntu_12_bold.h"
#include "builtinFonts/ubuntu_12_regular.h"
#include "builtinFonts/ubuntu_8_regular.h"
#include "fontIds.h"

enum class Color { White, LightGray, DarkGray, Black };

class GfxRenderer {
 public:
  struct Box {
    int x, y, width, height;
  };
  enum class Fill { Outline, Light, Dark, Black };
  struct Shape : Box {
    Fill fill;
  };
  struct Text {
    std::string text;
    Box box;  // y is the top of the line, height its line height
  };

  GfxRenderer(const int width, const int height) : width_(width), height_(height) {}

  // The framebuffer comes back white, as on the device.
  class FrameBufferLoan {
   public:
    explicit FrameBufferLoan(GfxRenderer& renderer) : renderer_(renderer) {}
    ~FrameBufferLoan() { renderer_.clearScreen(); }
    FrameBufferLoan(const FrameBufferLoan&) = delete;
    FrameBufferLoan& operator=(const FrameBufferLoan&) = delete;

   private:
    GfxRenderer& renderer_;
  };

  mutable std::vector<Text> texts;
  mutable std::vector<Shape> shapes;
  mutable std::vector<Box> images;
  mutable std::vector<Box> lines;  // from the first point, with the signed distance to the second

  int getScreenWidth() const { return width_; }
  int getScreenHeight() const { return height_; }
  int getLineHeight(const int fontId) const { return data(fontId, EpdFontFamily::REGULAR)->advanceY; }
  int getTextWidth(const int fontId, const char* text,
                   const EpdFontFamily::Style style = EpdFontFamily::REGULAR) const {
    if (text == nullptr || *text == '\0') return 0;
    int w = 0, h = 0;
    EpdFont(data(fontId, style)).getTextDimensions(text, &w, &h);
    return w;
  }

  void clearScreen() const {
    texts.clear();
    shapes.clear();
    images.clear();
    lines.clear();
  }
  template <typename Mode>
  void displayBuffer(Mode) const {}
  void drawText(const int fontId, const int x, const int y, const char* text, bool = true,
                const EpdFontFamily::Style style = EpdFontFamily::REGULAR) const {
    if (text == nullptr || *text == '\0') return;
    texts.push_back({text, {x, y, getTextWidth(fontId, text, style), getLineHeight(fontId)}});
  }
  void drawCenteredText(const int fontId, const int y, const char* text, const bool black = true,
                        const EpdFontFamily::Style style = EpdFontFamily::REGULAR) const {
    drawText(fontId, (width_ - getTextWidth(fontId, text, style)) / 2, y, text, black, style);
  }
  void fillRect(const int x, const int y, const int w, const int h, bool = true) const {
    shapes.push_back({{x, y, w, h}, Fill::Black});
  }
  void drawRect(const int x, const int y, const int w, const int h, bool = true) const {
    shapes.push_back({{x, y, w, h}, Fill::Outline});
  }
  void drawRect(const int x, const int y, const int w, const int h, int, bool) const { drawRect(x, y, w, h); }
  void drawLine(const int x1, const int y1, const int x2, const int y2, int, bool) const {
    lines.push_back({x1, y1, x2 - x1, y2 - y1});
  }
  void drawImage(const uint8_t*, const int x, const int y, const int w, const int h) const {
    images.push_back({x, y, w, h});
  }
  // A white fill hides what is under it and is not recorded.
  void fillRoundedRect(const int x, const int y, const int w, const int h, int, const Color color) const {
    if (color == Color::White) return;
    const Fill fill = color == Color::Black ? Fill::Black : color == Color::LightGray ? Fill::Light : Fill::Dark;
    shapes.push_back({{x, y, w, h}, fill});
  }
  void fillRectDither(const int x, const int y, const int w, const int h, const Color color) const {
    shapes.push_back({{x, y, w, h}, color == Color::LightGray ? Fill::Light : Fill::Dark});
  }
  void drawRoundedRect(const int x, const int y, const int w, const int h, int, int, bool) const {
    shapes.push_back({{x, y, w, h}, Fill::Outline});
  }

  // A shortened text ends in "…", as in the device renderer.
  std::string truncatedText(const int fontId, const char* text, const int maxWidth,
                            const EpdFontFamily::Style style = EpdFontFamily::REGULAR) const {
    std::string out = text;
    if (getTextWidth(fontId, text, style) <= maxWidth) return out;
    while (!out.empty() && getTextWidth(fontId, (out + "\xe2\x80\xa6").c_str(), style) >= maxWidth) {
      while (out.size() > 1 && (static_cast<unsigned char>(out.back()) & 0xC0) == 0x80) out.pop_back();
      out.pop_back();
    }
    return out + "\xe2\x80\xa6";
  }
  // Breaks at spaces; the last line takes the rest, shortened.
  std::vector<std::string> wrappedText(const int fontId, const char* text, const int maxWidth,
                                       const int maxLines) const {
    std::vector<std::string> lines;
    const std::string all = text;
    size_t start = 0;
    while (start < all.size()) {
      if (static_cast<int>(lines.size()) == maxLines - 1) {
        lines.push_back(truncatedText(fontId, all.c_str() + start, maxWidth));
        break;
      }
      size_t end = std::min(all.find(' ', start), all.size());
      while (end < all.size()) {
        const size_t next = std::min(all.find(' ', end + 1), all.size());
        if (getTextWidth(fontId, all.substr(start, next - start).c_str()) > maxWidth) break;
        end = next;
      }
      lines.push_back(all.substr(start, end - start));
      start = end + 1;
    }
    return lines;
  }

 private:
  static const EpdFontData* data(const int fontId, const EpdFontFamily::Style style) {
    const bool bold = style == EpdFontFamily::BOLD;
    switch (fontId) {
      case NOTOSANS_18_FONT_ID:
        return bold ? &notosans_18_bold : &notosans_18_regular;
      case UI_12_FONT_ID:
        return bold ? &ubuntu_12_bold : &ubuntu_12_regular;
      case UI_10_FONT_ID:
        return bold ? &ubuntu_10_bold : &ubuntu_10_regular;
      default:
        return &ubuntu_8_regular;  // SMALL_FONT_ID, regular only
    }
  }
  int width_;
  int height_;
};
