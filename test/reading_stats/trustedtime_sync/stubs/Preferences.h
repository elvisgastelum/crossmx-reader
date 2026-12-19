// Host stub for the NVS floor: keeps the last written value for the process.
#pragma once
#include <cstdint>

namespace fake_nvs {
inline int64_t storedFloor = 0;
}  // namespace fake_nvs

struct Preferences {
  bool begin(const char*, bool) { return true; }
  int64_t getLong64(const char*, int64_t value) { return value ? value : fake_nvs::storedFloor; }
  void putLong64(const char*, int64_t v) { fake_nvs::storedFloor = v; }
  void end() {}
};
