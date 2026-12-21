#pragma once

#if CROSSMX_READING_STATS

#include <cstdint>

#include "SleepPolicy.h"
#include "readingstats/time/ClockPolicy.h"
#include "readingstats/time/TimeState.h"

// When a power-button wake on an X4 shows the "Syncing device" page: the clock is kept in sleep, its time is not
// trusted, and a sync could run. It reads nothing; SplashRun.cpp collects the inputs and asks.
namespace splashRule {

// One try in 3 hours, so a device with no network does not wait 20 s at every wake.
constexpr uint32_t INTERVAL_S = 3 * 60 * 60;

struct Inputs {
  bool userWake = false;  // a power-button wake, not a restart, a flash or a timer
  bool keepClockSetting = false;
  sleepPolicy::Board board = sleepPolicy::Board::Unsure;
  timeState::State time = timeState::State::Trusted;
  uint32_t secondsSinceAttempt = sleepPolicy::NEVER;  // splash attempts of this power-on only
  bool savedWifi = false;
  sleepPolicy::Battery battery;
  bool usbPower = false;
};

inline bool shows(const Inputs& in) {
  return in.userWake && clockPolicy::keepsClock(in.keepClockSetting, in.board) &&
         in.time != timeState::State::Trusted && in.secondsSinceAttempt >= INTERVAL_S &&
         sleepPolicy::wifiAllowed(in.battery, in.usbPower, in.savedWifi);
}

}  // namespace splashRule

#endif
