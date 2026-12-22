// Host stub: one released and one pressed button per frame, set by the test.
#pragma once
#include <optional>

class MappedInputManager {
 public:
  enum class Button { Back, Confirm, Left, Right, Up, Down, Power, PageBack, PageForward, NavPrevious, NavNext };
  struct Labels {
    const char* btn1;
    const char* btn2;
    const char* btn3;
    const char* btn4;
  };

  std::optional<Button> released;
  std::optional<Button> pressed;

  bool wasReleased(const Button button) const { return released == button; }
  bool wasPressed(const Button button) const { return pressed == button; }
  Labels mapLabels(const char* back, const char* confirm, const char* previous, const char* next) const {
    return {back, confirm, previous, next};
  }
};
