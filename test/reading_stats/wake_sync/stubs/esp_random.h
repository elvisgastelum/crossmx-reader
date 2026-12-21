// Host stub: a fixed random word, and deterministic bytes 1, 2, 3, ... for esp_fill_random.
#pragma once
#include <cstddef>
#include <cstdint>

namespace fake_random {
inline uint32_t next = 0xABCD1234;
inline uint8_t nextByte = 0;
}  // namespace fake_random

inline uint32_t esp_random() { return fake_random::next; }
inline void esp_fill_random(void* buffer, const size_t size) {
  auto* bytes = static_cast<uint8_t*>(buffer);
  for (size_t i = 0; i < size; ++i) bytes[i] = ++fake_random::nextByte;
}
