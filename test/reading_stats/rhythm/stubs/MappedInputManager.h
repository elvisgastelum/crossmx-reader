#pragma once

#include <optional>

// Reports the one button edge the test sets.
class MappedInputManager {
 public:
  enum class Button { Back, NavPrevious, NavNext };
  struct Labels {
    const char* btn1;
    const char* btn2;
    const char* btn3;
    const char* btn4;
  };

  std::optional<Button> pressed;
  std::optional<Button> released;

  bool wasPressed(const Button button) const { return pressed == button; }
  bool wasReleased(const Button button) const { return released == button; }
  Labels mapLabels(const char* back, const char* confirm, const char* previous, const char* next) const {
    return {back, confirm, previous, next};
  }
};
