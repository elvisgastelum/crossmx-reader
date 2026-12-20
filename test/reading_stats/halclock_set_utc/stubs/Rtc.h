// Host stub for the SDK RTC (freeink-sdk libs/hardware/Rtc/include/Rtc.h): the same DateTime
// and call shape, backed by a variable standing in for the chip.
#pragma once
#include <Arduino.h>

#include <cstdint>

namespace fake_rtc {
struct DateTime {
  uint16_t year = 2000;
  uint8_t month = 1;
  uint8_t day = 1;
  uint8_t hour = 0;
  uint8_t minute = 0;
  uint8_t second = 0;
  uint8_t weekday = 0;
};
inline bool present = true;
inline bool setSucceeds = true;
inline DateTime chip;  // an unset chip answers 2000-01-01 00:00:00
inline int nowCalls = 0;
inline int setCalls = 0;
}  // namespace fake_rtc

class Rtc {
 public:
  using DateTime = fake_rtc::DateTime;
  bool begin() { return fake_rtc::present; }
  bool now(DateTime& out) {
    ++fake_rtc::nowCalls;
    out = fake_rtc::chip;
    return fake_rtc::present;
  }
  bool set(const DateTime& dt) {
    ++fake_rtc::setCalls;
    if (!fake_rtc::setSucceeds) return false;
    fake_rtc::chip = dt;
    return true;
  }
};
