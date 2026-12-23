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

struct Layout {
  Area area;
  int top = 0;  // of the first day, without the cut note
  Heights heights;
};

// dateNote: the note on estimated dates, or nullptr. It and the note on other readers take room on every page.
Layout measure(const GfxRenderer& renderer, const Area& area, const TimelineStore& store, const char* dateNote);
void draw(const GfxRenderer& renderer, const Layout& layout, const Pager& pager, const TimelineStore& store,
          const char* dateNote);
// The item of the page at y, or -1.
int itemAt(const Layout& layout, const Pager& pager, int y);
// A message in place of the journal, wrapped and centered.
void drawMessage(const GfxRenderer& renderer, const Area& area, const char* message);

}  // namespace timeline
}  // namespace readingstats
#endif
