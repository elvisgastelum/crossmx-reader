// Host stub for the TrustedTime sync test: a fake millis() clock that delay() advances.
#pragma once
#include <sys/time.h>

#include <cstdint>  // fixed-width types, as the real Arduino.h provides
#include <cstdlib>
#include <ctime>

using portMUX_TYPE = int;
#define portMUX_INITIALIZER_UNLOCKED 0
#define portENTER_CRITICAL(lock) ((void)(lock))
#define portEXIT_CRITICAL(lock) ((void)(lock))

namespace fake_arduino {
inline unsigned long ticks = 0;
inline int configurations = 0;
// Called after every delay(), with the new tick: lets a test make something happen while a loop waits.
inline void (*onDelay)(unsigned long ticks) = nullptr;
}  // namespace fake_arduino

inline unsigned long millis() { return fake_arduino::ticks; }
inline void delay(unsigned long ms) {
  fake_arduino::ticks += ms;
  if (fake_arduino::onDelay) fake_arduino::onDelay(fake_arduino::ticks);
}
inline void configTzTime(const char* tz, const char*) {
  ++fake_arduino::configurations;
  setenv("TZ", tz, 1);
  tzset();
}
