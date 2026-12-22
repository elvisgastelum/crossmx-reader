#if CROSSMX_READING_STATS
#include "WrapText.h"

#include <GfxRenderer.h>

#include <cstdint>
#include <cstring>

namespace readingstats {

namespace {
constexpr size_t kLineBytes = 128;  // longest wrapped line
}  // namespace

void copyText(char* dst, const size_t cap, const char* src, size_t srcLen) {
  size_t n = 0;
  if (src != nullptr) {
    while (n < srcLen && src[n] != '\0') ++n;
  }
  if (n > cap - 1) n = cap - 1;
  // Stopping on a continuation byte (10xxxxxx) means the cut is mid-character.
  while (n > 0 && src != nullptr && src[n] != '\0' && n < srcLen && (static_cast<uint8_t>(src[n]) & 0xC0) == 0x80) --n;
  if (n > 0) memcpy(dst, src, n);
  dst[n] = '\0';
}

int wrapText(const GfxRenderer& renderer, const int fontId, const char* text, const int x, const int y, const int width,
             const bool center, const bool draw) {
  const int lineHeight = renderer.getLineHeight(fontId);
  char line[kLineBytes];
  size_t lineLen = 0;
  line[0] = '\0';
  int lines = 0;

  const auto flush = [&]() {
    if (lineLen == 0) return;
    if (draw) {
      const int lineX = center ? x + (width - renderer.getTextWidth(fontId, line)) / 2 : x;
      renderer.drawText(fontId, lineX, y + lines * lineHeight, line);
    }
    ++lines;
    lineLen = 0;
    line[0] = '\0';
  };

  const char* p = text;
  while (p != nullptr && *p != '\0') {
    while (*p == ' ') ++p;
    const char* end = p;
    while (*end != '\0' && *end != ' ') ++end;
    if (end == p) break;
    const size_t wordLen = static_cast<size_t>(end - p);

    if (lineLen > 0) {
      // Try the word on the current line.
      char joined[kLineBytes];
      const size_t joinedLen = lineLen + 1 + wordLen;
      bool fits = false;
      if (joinedLen < kLineBytes) {
        memcpy(joined, line, lineLen);
        joined[lineLen] = ' ';
        memcpy(joined + lineLen + 1, p, wordLen);
        joined[joinedLen] = '\0';
        fits = renderer.getTextWidth(fontId, joined) <= width;
      }
      if (fits) {
        memcpy(line, joined, joinedLen + 1);
        lineLen = joinedLen;
        p = end;
        continue;
      }
      flush();
    }
    copyText(line, kLineBytes, p, wordLen);
    lineLen = strlen(line);
    p = end;
  }
  flush();
  return lines;
}

}  // namespace readingstats
#endif
