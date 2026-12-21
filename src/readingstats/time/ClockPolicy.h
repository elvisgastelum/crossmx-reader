#pragma once

#if CROSSMX_READING_STATS

#include <cstdint>

#if defined(CROSSMX_HOST_TEST)
namespace fake {
inline bool keepsClock = false;  // what clockPolicy::keepsClock() answers in a host test
}  // namespace fake
#endif

// When a network sync still counts as trusted time. A board whose clock keeps running through sleep drifts, so
// its last sync is trusted for TRUST_S only. A board that loses the clock in sleep keeps the older rule: a sync
// is trusted for the whole power-on.
namespace clockPolicy {

constexpr int64_t TRUST_S = 6 * 60 * 60;

// Does the clock keep running in sleep? Device: the build flag CROSSMX_KEEP_CLOCK_TEST (off when undefined).
// Host test: fake::keepsClock.
inline bool keepsClock() {
#if defined(CROSSMX_HOST_TEST)
  return fake::keepsClock;
#elif CROSSMX_KEEP_CLOCK_TEST
  return true;
#else
  return false;
#endif
}

// The one rule. `lastSync` is the network time of the latest step and `rawNow` the system clock now. Callers ask
// only when a sync happened this power-on.
constexpr bool syncTrusted(const bool keepsClock, const int64_t lastSync, const int64_t rawNow) {
  if (!keepsClock) return true;
  return rawNow >= lastSync && rawNow - lastSync < TRUST_S;
}

}  // namespace clockPolicy

#endif
