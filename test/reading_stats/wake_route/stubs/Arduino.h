// Host stub for the wake route test: a scripted USB pin, a scripted analogReadMilliVolts() and no-op pin calls.
#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

#include "FakeHardware.h"
#include "driver/gpio.h"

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
inline void delay(uint32_t ms) { fake_hw::nowMs += ms; }
inline unsigned long millis() { return fake_hw::nowMs; }
inline int getCpuFrequencyMhz() { return 160; }
inline bool setCpuFrequencyMhz(int) { return true; }
inline void delayMicroseconds(uint32_t) {}

class HardwareSerial {};
inline HardwareSerial Serial;
