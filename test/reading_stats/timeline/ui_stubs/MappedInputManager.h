// Host stub: the input of one frame, set by the test.
#pragma once
#include <Arduino.h>  // millis() for ButtonNavigator.cpp, as in the real header

#include <optional>

class MappedInputManager {
 public:
  enum class Button { Back, Confirm, NavPrevious, NavNext };
  enum class SwipeDir { None, Left, Right, Up, Down };
  struct Labels {
    const char* btn1;
    const char* btn2;
    const char* btn3;
    const char* btn4;
  };

  std::optional<Button> released;
  std::optional<Button> pressed;
  std::optional<Button> held;
  SwipeDir swipe = SwipeDir::None;
  int tapY = -1;

  bool wasReleased(const Button button) const { return released == button; }
  bool wasPressed(const Button button) const { return pressed == button; }
  bool isPressed(const Button button) const { return held == button; }
  unsigned long getHeldTime() const { return held ? 600 : 0; }
  SwipeDir wasSwipe() const { return swipe; }
  bool wasScreenTapped(int& x, int& y) const {
    x = 100;
    y = tapY;
    return tapY >= 0;
  }
  Labels mapLabels(const char* back, const char* confirm, const char* previous, const char* next) const {
    return {back, confirm, previous, next};
  }
};
