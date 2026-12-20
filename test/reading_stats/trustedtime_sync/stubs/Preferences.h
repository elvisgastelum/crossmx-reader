// Host stub for NVS: the time floor and the power-on counter keep their last written value for the process.
// Keys "span" and "floor" use the two fixed values; any other key lives in a small in-memory map.
#pragma once
#include <cstdint>
#include <cstring>
#include <map>
#include <string>
#include <vector>

namespace fake_nvs {
inline int64_t storedFloor = 0;
inline uint32_t storedSpan = 0;
inline bool opens = true;   // false: NVS cannot be opened
inline bool writes = true;  // false: a write stores nothing and reports 0 bytes
inline std::map<std::string, std::vector<uint8_t>>& keyed() {
  static std::map<std::string, std::vector<uint8_t>> map;
  return map;
}
inline void clearKeyed() { keyed().clear(); }
}  // namespace fake_nvs

struct Preferences {
  bool begin(const char*, bool) { return fake_nvs::opens; }
  int64_t getLong64(const char* key, int64_t value) {
    if (!std::strcmp(key, "floor")) return value ? value : fake_nvs::storedFloor;
    return value;
  }
  void putLong64(const char* key, int64_t v) {
    if (!std::strcmp(key, "floor")) fake_nvs::storedFloor = v;
  }
  uint32_t getUInt(const char* key, uint32_t value) {
    if (!std::strcmp(key, "span")) return fake_nvs::storedSpan ? fake_nvs::storedSpan : value;
    auto it = fake_nvs::keyed().find(key);
    if (it == fake_nvs::keyed().end() || it->second.size() != sizeof(uint32_t)) return value;
    uint32_t out;
    std::memcpy(&out, it->second.data(), sizeof(out));
    return out;
  }
  size_t putUInt(const char* key, uint32_t v) {
    if (!fake_nvs::writes) return 0;
    if (!std::strcmp(key, "span")) {
      fake_nvs::storedSpan = v;
    } else {
      const uint8_t* p = reinterpret_cast<const uint8_t*>(&v);
      fake_nvs::keyed()[key] = std::vector<uint8_t>(p, p + sizeof(v));
    }
    return sizeof(v);
  }
  size_t getBytes(const char* key, void* buf, size_t maxLen) {
    auto it = fake_nvs::keyed().find(key);
    if (it == fake_nvs::keyed().end()) return 0;
    const size_t n = it->second.size() < maxLen ? it->second.size() : maxLen;
    std::memcpy(buf, it->second.data(), n);
    return n;
  }
  size_t putBytes(const char* key, const void* buf, size_t len) {
    if (!fake_nvs::writes) return 0;
    const uint8_t* p = static_cast<const uint8_t*>(buf);
    fake_nvs::keyed()[key] = std::vector<uint8_t>(p, p + len);
    return len;
  }
  size_t getBytesLength(const char* key) {
    auto it = fake_nvs::keyed().find(key);
    return it == fake_nvs::keyed().end() ? 0 : it->second.size();
  }
  bool remove(const char* key) { return fake_nvs::keyed().erase(key) != 0; }
  bool isKey(const char* key) { return fake_nvs::keyed().count(key) != 0; }
  void end() {}
};
