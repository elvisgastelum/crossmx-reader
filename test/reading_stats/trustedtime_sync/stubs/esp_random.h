// Host stub: a fixed random word.
#pragma once
#include <cstdint>

namespace fake_random {
inline uint32_t next = 0xABCD1234;
}  // namespace fake_random

inline uint32_t esp_random() { return fake_random::next; }
