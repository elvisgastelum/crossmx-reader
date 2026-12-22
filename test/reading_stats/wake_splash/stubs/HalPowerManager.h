// Host stub: a scripted battery. Reads are counted so a test can see that none was made.
#pragma once
#include <cstdint>

namespace fake_battery {
inline bool known = true;
inline uint8_t percent = 50;
inline int reads = 0;
}  // namespace fake_battery

class HalPowerManager {
 public:
  bool readBatteryLevel(uint8_t& out, uint16_t* millivolts = nullptr) const {
    ++fake_battery::reads;
    if (!fake_battery::known) return false;
    out = fake_battery::percent;
    if (millivolts != nullptr) *millivolts = 3800;
    return true;
  }
  bool readBatteryPercentage(uint16_t& out) const {
    ++fake_battery::reads;
    if (!fake_battery::known) return false;
    out = fake_battery::percent;
    return true;
  }
};
inline HalPowerManager powerManager;
