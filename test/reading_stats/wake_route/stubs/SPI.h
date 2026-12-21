// Host stub: records the bus start and stop.
#pragma once
#include "FakeHardware.h"
struct SPIClass {
  void begin(int, int, int, int) { fake_hw::op("spi"); }
  void end() { fake_hw::op("spi end"); }
};
inline SPIClass SPI;
