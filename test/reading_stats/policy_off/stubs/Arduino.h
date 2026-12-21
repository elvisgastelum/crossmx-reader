// Host stub for the policy-off test: the pin recorder and scripted ADC of wake_route/ and the fake time of
// trustedtime_sync/ on ONE clock. millis() is fake_hw::nowMs and delay() moves it, so a sleep, a wake and a clock
// sync share the same time.
#pragma once
#include <sys/time.h>

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <vector>

#include "FakeHardware.h"
#include "driver/gpio.h"

using portMUX_TYPE = int;
#define portMUX_INITIALIZER_UNLOCKED 0
#define portENTER_CRITICAL(lock) ((void)(lock))
#define portEXIT_CRITICAL(lock) ((void)(lock))

inline constexpr uint8_t LOW = 0;
inline constexpr uint8_t HIGH = 1;
inline constexpr uint8_t INPUT = 0x01;
inline constexpr uint8_t OUTPUT = 0x03;
inline constexpr uint8_t INPUT_PULLUP = 0x05;
inline constexpr uint8_t INPUT_PULLDOWN = 0x09;

namespace fake_adc {
// Values returned by analogReadMilliVolts(), in order; the last one repeats when they run out.
inline std::vector<uint32_t> script;
inline size_t next = 0;
inline int reads = 0;

inline void feed(std::vector<uint32_t> values) {
  script = std::move(values);
  next = 0;
  reads = 0;
}
}  // namespace fake_adc

namespace fake_arduino {
inline unsigned long& ticks = fake_hw::nowMs;
inline int configurations = 0;
// Called after every delay(), with the new tick: lets a test make something happen while a loop waits.
inline void (*onDelay)(unsigned long ticks) = nullptr;
}  // namespace fake_arduino

inline uint32_t analogReadMilliVolts(uint8_t) {
  ++fake_adc::reads;
  if (fake_adc::script.empty()) return 0;
  const size_t i = fake_adc::next < fake_adc::script.size() ? fake_adc::next++ : fake_adc::script.size() - 1;
  return fake_adc::script[i];
}
inline void pinMode(uint8_t pin, uint8_t mode) {
  if (mode == OUTPUT) fake_hw::op("output", pin);
}
inline void digitalWrite(uint8_t pin, uint8_t level) { fake_hw::op(level ? "high" : "low", pin); }
inline int digitalRead(uint8_t pin) { return pin == 20 && fake_hw::usb ? 1 : 0; }
inline unsigned long millis() { return fake_hw::nowMs; }
inline void delay(unsigned long ms) {
  fake_hw::nowMs += ms;
  if (fake_arduino::onDelay) fake_arduino::onDelay(fake_hw::nowMs);
}
inline void configTzTime(const char* tz, const char*) {
  ++fake_arduino::configurations;
  setenv("TZ", tz, 1);
  tzset();
}
inline int getCpuFrequencyMhz() { return 160; }
inline bool setCpuFrequencyMhz(int) { return true; }
inline void delayMicroseconds(uint32_t) {}
inline float temperatureRead() { return 25.0f; }

class HardwareSerial {};
inline HardwareSerial Serial;
