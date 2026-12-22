// Host stub for the Back cancel test: the input frame the test scripts, made on every update().
#pragma once
#include <functional>

class MappedInputManager {
 public:
  enum class Button { Back, Confirm };

  struct Frame {
    bool backPressed = false;  // Back is down
    bool backEdge = false;     // Back went down in this frame
    bool home = false;
  };

  std::function<Frame()> read = [] { return Frame{}; };
  mutable Frame frame;
  mutable int updates = 0;
  mutable bool deferred = true;  // false once an update() did not defer the Home button action

  void update(const bool deferHomeButtonAction = false) const {
    ++updates;
    deferred = deferred && deferHomeButtonAction;
    frame = read();
  }
  bool isPressed(const Button button) const { return button == Button::Back && frame.backPressed; }
  bool wasPressed(const Button button) const { return button == Button::Back && frame.backEdge; }
  bool wasHomeGesture() const { return frame.home; }
};
