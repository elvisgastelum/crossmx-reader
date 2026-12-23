#pragma once

#if CROSSMX_READING_STATS
#include <cstdint>

#include "TimelineModel.h"

class GfxRenderer;

// Layout and drawing of the Timeline screen below its header.
namespace readingstats {
namespace timeline {

struct Area {
  int x = 0;
  int y = 0;
  int width = 0;
  int height = 0;
};

// Notes under the summary of every page, tr() texts or nullptr.
struct Notes {
  const char* date = nullptr;     // the dates are estimated
  const char* held = nullptr;     // sessions without a date are left out
  const char* readers = nullptr;  // reading of other readers is left out
};

struct Layout {
  Area area;
  Notes notes;
  int top = 0;  // of the first day, without the cut note
  Heights heights;
};

Layout measure(const GfxRenderer& renderer, const Area& area, const TimelineStore& store, const Notes& notes);
void draw(const GfxRenderer& renderer, const Layout& layout, const Pager& pager, const TimelineStore& store);
// The item of the page at y, or -1.
int itemAt(const Layout& layout, const Pager& pager, int y);
// A message in place of the journal, wrapped and centered.
void drawMessage(const GfxRenderer& renderer, const Area& area, const char* message);

}  // namespace timeline
}  // namespace readingstats
#endif
