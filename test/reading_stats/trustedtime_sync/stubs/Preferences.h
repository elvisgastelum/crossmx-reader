// Host stub for NVS: the time floor and the power-on counter keep their last written value for the process.
#pragma once
#include <cstdint>

namespace fake_nvs {
inline int64_t storedFloor = 0;
inline uint32_t storedSpan = 0;
inline bool opens = true;   // false: NVS cannot be opened
inline bool writes = true;  // false: a write stores nothing and reports 0 bytes
}  // namespace fake_nvs

struct Preferences {
  bool begin(const char*, bool) { return fake_nvs::opens; }
  int64_t getLong64(const char*, int64_t value) { return value ? value : fake_nvs::storedFloor; }
  void putLong64(const char*, int64_t v) { fake_nvs::storedFloor = v; }
  uint32_t getUInt(const char*, uint32_t value) { return fake_nvs::storedSpan ? fake_nvs::storedSpan : value; }
  size_t putUInt(const char*, uint32_t v) {
    if (!fake_nvs::writes) return 0;
    fake_nvs::storedSpan = v;
    return sizeof(v);
  }
  void end() {}
};
