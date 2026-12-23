// Host stub: a heap of TOTAL bytes less what operator new has handed out (TimelineStoreTest.cpp counts it).
#pragma once
#include <cstddef>

namespace fakeheap {
inline constexpr size_t TOTAL = 200000;
inline size_t used = 0;
inline size_t peak = 0;
}  // namespace fakeheap

struct HalMemory {
  struct Heap {
    size_t freeBytes;
    size_t largestBlockBytes;
  };
  static Heap getDefaultHeap() {
    const size_t left = fakeheap::used < fakeheap::TOTAL ? fakeheap::TOTAL - fakeheap::used : 0;
    return {left, left};
  }
};
