#pragma once

#if CROSSMX_READING_STATS
#include <atomic>
#include <cstdint>

#include "components/OptionPopup.h"
#include "readingstats/SleepStats.h"

class GfxRenderer;
class MappedInputManager;

namespace readingstats {

// "Stats on Sleep Screen" row at the bottom of the Reading Stats menu. The
// menu only forwards to it. Confirm opens an OptionPopup with the choices, the
// stored one highlighted, and a note that a choice replaces the Sleep Screen
// setting. Selecting a choice stores it in SleepStats::PATH; Back closes the
// popup unchanged.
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
  // Loop task. True when the pass had input for the open popup, or the popup
  // just closed; the menu then skips its own handling and requests a render.
  bool handleInput(MappedInputManager& input);
  // Render task. True while the popup is open. The menu requests a render for
  // every input pass, so the popup draws only when it changed.
  bool render(GfxRenderer& renderer, MappedInputManager& input);

 private:
  // Shared by the loop task (input) and the render task (drawing).
  std::atomic<uint8_t> style;
  std::atomic<bool> dirty{false};
  OptionPopup popup;
};

}  // namespace readingstats
#endif
