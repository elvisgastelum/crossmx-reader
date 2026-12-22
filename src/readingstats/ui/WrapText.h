#pragma once

#if CROSSMX_READING_STATS
#include <cstddef>
#include <cstdint>

class GfxRenderer;

namespace readingstats {

// Copies up to srcLen bytes of src into dst (capacity cap), cutting at a UTF-8
// boundary so a multi-byte sequence is never split. nullptr copies "".
void copyText(char* dst, size_t cap, const char* src, size_t srcLen = SIZE_MAX);

// Greedy word wrap into a stack line buffer; GfxRenderer::wrappedText returns
// a std::vector, which would allocate on every repaint. A word wider than the width gets
// its own line and may be clipped. Draws only when draw is true, so one routine
// measures and paints. Returns the line count.
int wrapText(const GfxRenderer& renderer, int fontId, const char* text, int x, int y, int width, bool center,
             bool draw);

}  // namespace readingstats
#endif
