// Host stub for reading-stats tests.
#pragma once
#include <cstddef>

struct HalMemory {
  struct Heap {
    size_t freeBytes;
    size_t largestBlockBytes;
  };
  static Heap getDefaultHeap() { return {200000, 100000}; }
};
