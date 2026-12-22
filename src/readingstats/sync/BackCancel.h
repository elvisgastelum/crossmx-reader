#pragma once

#if CROSSMX_READING_STATS

#include <Arduino.h>
#include <HalGPIO.h>

#include <cstdint>

#include "MappedInputManager.h"

// Back during a manual sync. The sync blocks the loop task, so this reads the buttons itself, between and during the
// requests. Home also cancels, but does no more than Back when the caller then restarts the device. Loop task only.
class BackCancel {
 public:
  explicit BackCancel(const MappedInputManager& input) : input(input) {}

  // Once true it stays true.
  bool requested() {
    const uint32_t now = static_cast<uint32_t>(millis());
    if (asked || now - polledAt < POLL_MS) return asked;
    polledAt = now;
    asked = poll();
    return asked;
  }
  static bool stop(void* const self) { return static_cast<BackCancel*>(self)->requested(); }

  // Call it when the sync ended: the release of the cancelling press must not also leave the next screen.
  void waitForRelease() const {
    poll();  // Back may have gone down since the last one
    while (input.isPressed(MappedInputManager::Button::Back)) {
      delay(POLL_MS);
      input.update(true);
    }
  }

 private:
  static constexpr uint32_t POLL_MS = 10;
  static constexpr uint32_t DEBOUNCE_MS = 6;

  const MappedInputManager& input;
  uint32_t polledAt = 0;
  bool asked = false;

  bool poll() const {
    if (sample()) return true;
    if (!gpio.rawInputActive()) return false;
    // Polls can be 100 ms apart. A button found down needs a second sample past the 5 ms debounce of the SDK.
    delay(DEBOUNCE_MS);
    return sample();
  }

  bool sample() const {
    input.update(true);
    return input.isPressed(MappedInputManager::Button::Back) || input.wasPressed(MappedInputManager::Button::Back) ||
           input.wasHomeGesture();
  }
};

#endif
