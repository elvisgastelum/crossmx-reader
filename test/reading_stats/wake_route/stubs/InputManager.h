// Host stub: only the power button does anything; the rest is what HalGPIO.cpp names.
#pragma once
#include <BoardConfig.h>

#include <cstdint>

#include "FakeHardware.h"

class InputManager {
 public:
  void begin() {}
  void update() {}
  bool isDebouncePending() const { return false; }
  bool isPowerButtonPressed() const { return fake_hw::powerPressed; }
  bool isPowerButtonPhysicallyPressed() const {
    return fake_hw::powerPressed && fake_hw::nowMs < fake_hw::powerReleasedAtMs;
  }

  uint8_t capacitivePageButtonMask() const { return 0; }
  bool prepareForDeepSleep() { return true; }
  void suppressTouchContact() {}
  unsigned long getHeldTime() const { return 0; }
  unsigned long getPowerButtonHeldTime() const { return 0; }
  unsigned long lastTouchHeldMs() const { return 0; }
  static void setSharedConfirmPowerShortPressEmitsPower(bool) {}
  template <typename... Args>
  bool isPressed(Args&&...) const {
    return false;
  }
  template <typename... Args>
  bool wasPressed(Args&&...) const {
    return false;
  }
  template <typename... Args>
  bool wasAnyPressed(Args&&...) const {
    return false;
  }
  template <typename... Args>
  bool wasReleased(Args&&...) const {
    return false;
  }
  template <typename... Args>
  bool wasAnyReleased(Args&&...) const {
    return false;
  }
  template <typename... Args>
  bool isAdcLadderPhysicallyPressed(Args&&...) const {
    return false;
  }
  template <typename... Args>
  bool wasHomeKeyPressed(Args&&...) const {
    return false;
  }
  template <typename... Args>
  bool wasHomeKeyTapped(Args&&...) const {
    return false;
  }
  template <typename... Args>
  bool wasHomeKeyLongPressed(Args&&...) const {
    return false;
  }
  template <typename... Args>
  bool hasToggleSwitch(Args&&...) const {
    return false;
  }
  template <typename... Args>
  bool isToggleSwitchOn(Args&&...) const {
    return false;
  }
  template <typename... Args>
  bool hasTouch(Args&&...) const {
    return false;
  }
  template <typename... Args>
  bool wasTouchTap(Args&&...) const {
    return false;
  }
  template <typename... Args>
  bool wasTouchPressedAt(Args&&...) const {
    return false;
  }
  template <typename... Args>
  bool wasTouchReleased(Args&&...) const {
    return false;
  }
  template <typename... Args>
  bool isTouchTapCandidate(Args&&...) const {
    return false;
  }
  template <typename... Args>
  bool isTouchHeldAt(Args&&...) const {
    return false;
  }
  template <typename... Args>
  bool wasTouchLongPress(Args&&...) const {
    return false;
  }
  template <typename... Args>
  bool wasSwipe(Args&&...) const {
    return false;
  }
  template <typename... Args>
  bool wasTouchActivity(Args&&...) const {
    return false;
  }
};
