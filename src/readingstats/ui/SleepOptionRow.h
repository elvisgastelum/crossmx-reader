#pragma once

#if CROSSMX_READING_STATS
#include <atomic>
#include <cstdint>

#include "readingstats/SleepStats.h"

class GfxRenderer;
class MappedInputManager;

namespace readingstats {

// "Stats on Sleep Screen" row at the bottom of the Reading Stats menu. The
// menu only forwards to it. Confirm opens a popup with Off / Full / Cover +
// band, the stored choice highlighted, and a note that the choice replaces the
// Sleep Screen setting. Confirm there stores the choice in SleepStats::PATH;
// Back closes it unchanged.
class SleepOptionRow {
 public:
  // Reads the stored choice once.
  SleepOptionRow() : style(static_cast<uint8_t>(SleepStats::load())) {}

  const char* label() const;
  // No value column: label and choice do not fit one row (Spanish needs 512 of
  // 396 px), so the popup shows the choice.
  const char* value() const { return nullptr; }
  bool canActivate() const { return true; }
  void activate();
  // Loop task. True when the pass had input for the open popup; the menu then
  // skips its own handling and requests a render.
  bool handleInput(MappedInputManager& input);
  // Render task. True while the popup is open; it draws only when its content
  // changed, so a render request without a change refreshes nothing.
  bool render(GfxRenderer& renderer, MappedInputManager& input);

 private:
  // Shared by the loop task (input) and the render task (drawing).
  std::atomic<uint8_t> style;
  std::atomic<bool> open{false};
  std::atomic<uint8_t> cursor{0};  // highlighted choice while the popup is open
  std::atomic<bool> opened{false};  // set by activate(): draw even an unchanged cursor
  // Render task only: the cursor last drawn, or kNotDrawn.
  static constexpr int kNotDrawn = -1;
  int drawnCursor = kNotDrawn;
};

}  // namespace readingstats
#endif
