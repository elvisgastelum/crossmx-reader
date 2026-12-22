// Host stub: only what the clock step reads and writes, and whether the settings were loaded.
#pragma once
#include <cstdint>

struct CrossPointSettings {
  uint8_t clockHasBeenSynced = 0;
  int loads = 0;
  bool loadFromFile() {
    ++loads;
    return true;
  }
  bool saveToFile() { return true; }
};
inline CrossPointSettings SETTINGS;
