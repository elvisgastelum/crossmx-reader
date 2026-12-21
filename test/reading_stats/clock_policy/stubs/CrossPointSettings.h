#pragma once
#include <cstdint>

// Only the field the clock policy reads.
struct CrossPointSettings {
  uint8_t keepClockInSleep = 1;
};
inline CrossPointSettings SETTINGS;
