#pragma once

#if CROSSMX_READING_STATS
class GfxRenderer;
class MappedInputManager;

namespace readingstats {

// "Stats on Sleep Screen" row at the bottom of the Reading Stats menu. The
// menu only forwards to it, so the option can be wired here without editing
// the menu. Until then the row shows its label and does nothing.
class SleepOptionRow {
 public:
  const char* label() const;
  // Current choice shown in the value column, or nullptr for none.
  const char* value() const;
  // False while Confirm on the row does nothing; the menu then hides Select.
  bool canActivate() const;
  void activate();
  // Input and drawing for a popup the row may open. Each returns true when it
  // consumed the pass; the menu then skips its own handling.
  bool handleInput(MappedInputManager& input);
  bool render(GfxRenderer& renderer, MappedInputManager& input);
};

}  // namespace readingstats
#endif
