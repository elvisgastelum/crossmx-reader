// Host stub for reading-stats tests.
#pragma once
#include <ctime>

namespace fake {
inline time_t chipNow = 0;              // 0: no clock chip
inline void (*onChipRead)() = nullptr;  // runs inside utcNow(): something that happens during a read
}  // namespace fake
class HalClock {
 public:
  bool utcNow(time_t& out) const {
    if (fake::onChipRead) fake::onChipRead();
    if (fake::chipNow == 0) return false;
    out = fake::chipNow;
    return true;
  }
};
inline HalClock halClock;
