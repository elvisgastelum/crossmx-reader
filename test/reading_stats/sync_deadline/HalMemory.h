// Host stub: the shared HalMemory stub plus the ESP object that KOReaderSyncClient.cpp logs from.
#pragma once
#include "../harness/HalMemory.h"

struct EspStub {
  unsigned getFreeHeap() const { return 100000; }
};
inline EspStub ESP;
