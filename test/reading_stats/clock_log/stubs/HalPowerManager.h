// Host stub: a scripted battery, and the chip temperature that Arduino.h declares on the device.
#pragma once
#include <cstdint>

inline float temperatureRead() { return 25.0f; }

class HalPowerManager {
 public:
  uint8_t level = 50;

  bool readBatteryLevel(uint8_t& percent, uint16_t* millivolts = nullptr) const {
    percent = level;
    if (millivolts != nullptr) *millivolts = 3800;
    return true;
  }
};
inline HalPowerManager powerManager;
