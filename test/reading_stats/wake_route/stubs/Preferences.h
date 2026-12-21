// Host stub: the device override of the hardware namespace.
#pragma once
#include <cstdint>
#include <cstring>

#include "FakeHardware.h"

struct Preferences {
  bool begin(const char*, bool) { return true; }
  void end() {}
  uint8_t getUChar(const char* key, uint8_t value) {
    return std::strcmp(key, "dev_ovr") == 0 ? fake_hw::deviceOverride : value;
  }
  void putUChar(const char*, uint8_t) {}
};
