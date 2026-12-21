// Host stub: a heap the test sets, and the ESP object that KOReaderSyncClient.cpp logs from.
#pragma once
#include <cstddef>

namespace fake_heap {
inline size_t freeBytes = 200000;
inline size_t largestBlockBytes = 100000;
}  // namespace fake_heap

struct HalMemory {
  struct Heap {
    size_t freeBytes;
    size_t largestBlockBytes;
  };
  static Heap getDefaultHeap() { return {fake_heap::freeBytes, fake_heap::largestBlockBytes}; }
};

struct EspStub {
  unsigned getFreeHeap() const { return static_cast<unsigned>(fake_heap::freeBytes); }
};
inline EspStub ESP;
