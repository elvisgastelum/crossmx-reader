// Host stub for the chip repair tests: a clock chip that can be present or absent, unset, and written.
#pragma once
#include <ctime>

namespace fake {
inline time_t chipNow = 0;        // 0: the chip answers nothing
inline bool chipPresent = false;  // halClock.isAvailable()
inline int chipWrites = 0;        // setUtc() calls
inline time_t chipWritten = 0;    // the last value setUtc() wrote
inline bool chipWriteFails = false;
inline void (*onChipRead)() = nullptr;
}  // namespace fake

class HalClock {
 public:
  bool isAvailable() const { return fake::chipPresent; }
  bool utcNow(time_t& out) const {
    if (fake::chipNow == 0) return false;
    out = fake::chipNow;
    return true;
  }
  bool setUtc(time_t utc) {
    if (!fake::chipPresent || fake::chipWriteFails) return false;
    ++fake::chipWrites;
    fake::chipWritten = utc;
    fake::chipNow = utc;
    return true;
  }
};
inline HalClock halClock;
