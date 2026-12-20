// Host stub for the HalClock test: a fake millis() clock and a counter on the NTP entry point.
#pragma once
#include <sys/time.h>

#include <cstdio>
#include <cstdlib>
#include <ctime>

namespace fake_arduino {
inline unsigned long ticks = 1000;
inline int delays = 0;
inline int configurations = 0;
}  // namespace fake_arduino

inline unsigned long millis() { return fake_arduino::ticks; }
inline void delay(unsigned long ms) {
  ++fake_arduino::delays;
  fake_arduino::ticks += ms;
}
inline void configTzTime(const char* tz, const char*, const char* = nullptr, const char* = nullptr) {
  ++fake_arduino::configurations;
  setenv("TZ", tz, 1);
  tzset();
}
