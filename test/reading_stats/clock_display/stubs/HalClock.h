// Host stub for the clock display tests: a clock chip that can be present or absent, and counters that show
// whether the chip-only calls were used.
#pragma once
#include <cstdio>
#include <ctime>

namespace fake {
inline time_t chipNow = 0;        // 0: the chip answers nothing
inline bool chipPresent = false;  // halClock.isAvailable()
inline int chipDisplayCalls = 0;  // localTime() and formatTime() calls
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
  bool localTime(struct tm& out) const {
    ++fake::chipDisplayCalls;
    if (fake::chipNow == 0) return false;
    localtime_r(&fake::chipNow, &out);
    return true;
  }
  bool formatTime(char* buf, size_t size, bool) const {
    ++fake::chipDisplayCalls;
    if (fake::chipNow == 0) return false;
    snprintf(buf, size, "CHIP");
    return true;
  }
};
inline HalClock halClock;
