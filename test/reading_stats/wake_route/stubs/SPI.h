// Host stub: records the bus start.
#pragma once
#include "FakeHardware.h"
struct SPIClass {
  void begin(int, int, int, int) { fake_hw::op("spi"); }
};
inline SPIClass SPI;
