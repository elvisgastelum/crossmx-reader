// Host stub: the M5PM1 inline helpers name Wire, but the X4 ADC path never calls them.
#pragma once
#include <cstddef>
#include <cstdint>

struct TwoWire {
  void begin(int, int, uint32_t) {}
  void setTimeOut(int) {}
  void beginTransmission(uint8_t) {}
  size_t write(uint8_t) { return 1; }
  uint8_t endTransmission(bool = true) { return 4; }
  size_t requestFrom(uint8_t, size_t, uint8_t = 1) { return 0; }
  int read() { return 0; }
};
inline TwoWire Wire;
