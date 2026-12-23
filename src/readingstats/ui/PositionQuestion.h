#pragma once

#if CROSSMX_READING_STATS

#include <atomic>
#include <cstdint>

#include "AskBox.h"

class GfxRenderer;
class MappedInputManager;

namespace wakeSync {
struct Continuation;
}

namespace readingstats {

// Says when no button and no finger was held for a moment, so an old press does not reach the next screen.
class QuietInput {
 public:
  void restart();
  bool isQuiet(const MappedInputManager& input);

 private:
  uint32_t lastHeld_ = 0;
};

// The question about the further position of another device, on any screen: AskBox with the button hints of the current
// orientation. It takes input only once it is on the panel and nothing was held for a moment.
class PositionQuestion {
 public:
  // Under the render lock; call it again when the orientation changes.
  void open(const GfxRenderer& renderer, const wakeSync::Continuation& continuation);
  void close() { box_.close(); }  // under the render lock
  bool isOpen() const { return box_.isOpen(); }

  // Draws over the framebuffer. The caller shows it on the panel and then calls shown().
  void render(GfxRenderer& renderer, const MappedInputManager& input) const;
  void shown() { shown_ = true; }
  bool isShown() const { return shown_; }

  // Loop task. `redraw` is set when the selection changed.
  AskBox::Answer handleInput(const MappedInputManager& input, bool& redraw);

 private:
  enum class Input : uint8_t { NOT_SHOWN, SETTLING, OPEN };

  AskBox box_;
  QuietInput quiet_;
  std::atomic<bool> shown_{false};  // written by the render task, read by the loop task
  Input input_ = Input::NOT_SHOWN;
};

}  // namespace readingstats

#endif
