// Host stub for the stats upload tests: the shared harness clock plus isAvailable(),
// true while fake::chipNow is set (a board with a clock chip).
#pragma once
#include <ctime>

namespace fake {
inline time_t chipNow = 0;  // 0: no clock chip
}
class HalClock {
 public:
  bool isAvailable() const { return fake::chipNow != 0; }
  bool utcNow(time_t& out) const {
    if (fake::chipNow == 0) return false;
    out = fake::chipNow;
    return true;
  }
};
inline HalClock halClock;
