// Host stub: one input frame, set by the test.
#pragma once
#include <optional>
#include <utility>

class MappedInputManager {
 public:
  enum class Button { None, Back, Confirm, NavNext, NavPrevious };
  using Point = std::optional<std::pair<int, int>>;

  Button pressed = Button::None;
  Button released = Button::None;
  Point tapped;
  Point touched;

  bool wasPressed(const Button button) const { return pressed == button; }
  bool wasReleased(const Button button) const { return released == button; }
  bool wasScreenTapped(int& x, int& y) const { return read(tapped, x, y); }
  bool wasScreenTouchDown(int& x, int& y) const { return read(touched, x, y); }

 private:
  static bool read(const Point& point, int& x, int& y) {
    if (!point) return false;
    x = point->first;
    y = point->second;
    return true;
  }
};
