// Host stub: one input frame, set by the test.
#pragma once
#include <optional>
#include <utility>

class MappedInputManager {
 public:
  enum class Button { None, Back, Confirm, Left, Right, Up, Down, PageBack, PageForward, NavNext, NavPrevious };
  struct Labels {
    const char* btn1;
    const char* btn2;
    const char* btn3;
    const char* btn4;
  };
  using Point = std::optional<std::pair<int, int>>;

  Button pressed = Button::None;
  Button released = Button::None;
  Point tapped;
  Point touched;
  Button held = Button::None;
  bool powerHeld = false;
  Point touchHeld;

  bool wasPressed(const Button button) const { return pressed == button; }
  bool isPressed(const Button button) const { return held == button; }
  bool isPowerHeld() const { return powerHeld; }
  bool isScreenTouchHeld(int& x, int& y) const { return read(touchHeld, x, y); }
  Labels mapLabels(const char* back, const char* confirm, const char* previous, const char* next) const {
    return {back, confirm, previous, next};
  }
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
