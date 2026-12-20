// Host stub for the stats upload tests: deterministic bytes 1, 2, 3, ... from fake::nextRandom, and a fixed
// esp_random().
#pragma once
#include <cstddef>
#include <cstdint>

namespace fake {
inline uint8_t nextRandom = 0;
}
inline void esp_fill_random(void* buffer, const size_t size) {
  auto* bytes = static_cast<uint8_t*>(buffer);
  for (size_t i = 0; i < size; ++i) bytes[i] = ++fake::nextRandom;
}
// TimeSource draws a span counter from it; the value is unimportant here.
inline uint32_t esp_random() { return 0xABCD1234; }
