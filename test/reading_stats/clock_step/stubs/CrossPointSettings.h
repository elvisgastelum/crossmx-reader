#pragma once
#include <cstdint>

// Only what the clock step reads and writes.
struct CrossPointSettings {
  uint8_t clockHasBeenSynced = 0;
  int saves = 0;
  bool saveToFile() {
    ++saves;
    return true;
  }
};
inline CrossPointSettings SETTINGS;
