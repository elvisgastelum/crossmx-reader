// Host stub for reading-stats UI header tests. Shadows lib/hal/HalGPIO.h, which
// pulls in Arduino and the input driver. It keeps the names the real
// MappedInputManager.h uses; no member is defined, so calling one fails to link.
#pragma once

#include <cstdint>

class HalGPIO {
 public:
  bool isPressed(uint8_t buttonIndex) const;
  bool wasReleased(uint8_t buttonIndex) const;
  bool isPowerButtonPhysicallyPressed() const;
  bool hasTouch() const;

  static constexpr uint8_t BTN_BACK = 0;
  static constexpr uint8_t BTN_CONFIRM = 1;
  static constexpr uint8_t BTN_LEFT = 2;
  static constexpr uint8_t BTN_RIGHT = 3;
  static constexpr uint8_t BTN_UP = 4;
  static constexpr uint8_t BTN_DOWN = 5;
  static constexpr uint8_t BTN_POWER = 6;
};
