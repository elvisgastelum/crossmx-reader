// Host stub: HalGPIO.h holds an InputManager member; nothing here reads input.
#pragma once
class InputManager {
 public:
  bool isPowerButtonPressed() const { return false; }
  bool isPowerButtonPhysicallyPressed() const { return false; }
};
