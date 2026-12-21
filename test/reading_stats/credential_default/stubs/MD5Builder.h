// Host stub: the store only needs it to link; this test never reads the MD5.
#pragma once
#include <Arduino.h>

class MD5Builder {
 public:
  void begin() {}
  void add(const char*) {}
  void calculate() {}
  String toString() const { return String(""); }
};
