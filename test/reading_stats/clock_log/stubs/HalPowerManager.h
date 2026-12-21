// Host stub: a scripted battery; counts the calls that release the parked pins.
#pragma once
#include <cstdint>

class HalPowerManager {
 public:
  uint8_t level = 50;
  inline static int busReleases = 0;
  inline static int panelReleases = 0;

  bool readBatteryLevel(uint8_t& percent, uint16_t* millivolts = nullptr) const {
    percent = level;
    if (millivolts != nullptr) *millivolts = 3800;
    return true;
  }
  static void releaseParkedPins(bool withPanel = true) { ++(withPanel ? panelReleases : busReleases); }
};
inline HalPowerManager powerManager;
