#pragma once

#if CROSSMX_READING_STATS

#include <cstdint>

#include "readingstats/power/SleepPolicy.h"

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

// Is the setting offered on this board? Only a confirmed X4.
constexpr bool offered(const sleepPolicy::Board board) { return board == sleepPolicy::Board::X4; }

// The clock keeps running only when the setting is on and the board is offered it.
constexpr bool keepsClock(const bool setting, const sleepPolicy::Board board) { return setting && offered(board); }

// The board as HalGPIO detected it. After gpio.begin().
sleepPolicy::Board board();

// The device answer: the saved setting on a confirmed X4.
bool fromSettings();

// Does the clock keep running in sleep? Host test: fake::keepsClock. X4: the saved setting. Other boards: never.
inline bool keepsClock() {
#if defined(CROSSMX_HOST_TEST)
  return fake::keepsClock;
#elif FREEINK_DEVICE_X4
  return fromSettings();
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
