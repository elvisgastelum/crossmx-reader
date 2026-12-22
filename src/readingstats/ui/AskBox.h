#pragma once

#if CROSSMX_READING_STATS

#include <atomic>
#include <cstdint>

class GfxRenderer;
class MappedInputManager;

namespace readingstats {

// The question "You read further" over the current screen: continue at the position of another device, or stay. The
// caller draws the button hints, shows the framebuffer and acts on the answer. Text and layout are fixed members. The
// look is the same in every theme.
class AskBox {
 public:
  enum class Answer : uint8_t { NONE, CONTINUE, STAY };

  struct Area {
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;
    bool contains(const int px, const int py) const { return px >= x && px < x + width && py >= y && py < y + height; }
  };

  struct Question {
    float here = 0.0f;  // 0.0 to 1.0
    float there = 0.0f;
    int64_t readAt = 0;  // Unix time of the other position; 0 when not known, and the note is then left out
    int32_t today = -1;  // StatsMath day for "today" and "yesterday"; NO_DAY (-1) shows the date instead
    bool twelveHour = false;
  };

  // Opens the box centered in `area`, with "Continue" selected. Hold the render lock, and call it again when the
  // orientation changes. Draw the box once before handleInput().
  void open(const GfxRenderer& renderer, const Area& area, const Question& question);
  void close() { open_ = false; }  // under the render lock
  bool isOpen() const { return open_; }

  // Loop task. Call it only when no button or finger was held for a moment: a release from before the box answers it.
  // Back and a tap outside the box mean STAY. `redraw` is set when the selection changed.
  Answer handleInput(const MappedInputManager& input, bool& redraw);
  void render(const GfxRenderer& renderer) const;

 private:
  static constexpr int OPTIONS = 2;
  struct Option {
    char label[48] = "";
    char note[96] = "";
    Area area;
  };

  // Returns the height of the option at this width; draws it when `draw` is set.
  static int layoutOption(const GfxRenderer& renderer, const Option& option, bool draw);

  bool open_ = false;
  std::atomic<uint8_t> selected_{0};  // written by the loop task, read by the render task
  Area box_;
  Option options_[OPTIONS];  // Continue, Stay
};

}  // namespace readingstats

#endif
