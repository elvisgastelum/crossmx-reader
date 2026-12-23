#pragma once
#include <cstdint>

// Only what the clock step and the position question read and write.
struct CrossPointSettings {
  uint8_t clockHasBeenSynced = 0;
  uint8_t clockFormat = 0;
  int saves = 0;
  bool saveToFile() {
    ++saves;
    return true;
  }
};
inline CrossPointSettings SETTINGS;
