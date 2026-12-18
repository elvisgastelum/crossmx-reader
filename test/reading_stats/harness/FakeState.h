// Host stub for reading-stats tests. One call resets all fake state.
#pragma once
#include <HalClock.h>
#include <HalStorage.h>
#include <SecureHttpClient.h>
#include <TrustedTime.h>

namespace fake {
inline void resetAll() {
  reset();
  chipNow = 0;
  now = 1800000000;
  server = nullptr;
}
}  // namespace fake
