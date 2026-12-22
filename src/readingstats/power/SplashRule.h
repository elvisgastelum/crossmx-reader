#pragma once

#if CROSSMX_READING_STATS

#include <cstdint>

#include "SleepPolicy.h"

// When a wake that the user started shows the splash and syncs, on every board. It reads nothing; SplashRun.cpp
// collects the inputs and asks.
namespace splashRule {

constexpr uint32_t INTERVAL_S = 3 * 60 * 60;

struct Inputs {
  bool userWake = false;       // a power-button wake, not a restart, a flash or a timer
  bool automaticSync = false;  // the saved setting; false when it cannot be read
  bool account = false;        // a sync account is set
  bool clockChip = false;      // the board keeps the time in a clock chip
  bool chipTimeSet = false;    // and that chip holds the time
  bool keepsClock = false;     // no chip, but the clock runs through sleep: clockPolicy::keepsClock()
  bool networkTime = false;    // SNTP has set that clock since the power came on
  // syncAge::seconds(). Not used on a board that cannot measure it.
  uint32_t secondsSinceSync = sleepPolicy::NEVER;
  bool savedWifi = false;
  sleepPolicy::Battery battery;
  bool usbPower = false;
};

// The only reason for a splash without an account.
inline bool clockNeedsSetting(const Inputs& in) {
  return in.clockChip ? !in.chipTimeSet : !(in.keepsClock && in.networkTime);
}

inline bool due(const Inputs& in) {
  if (!in.userWake || !in.automaticSync) return false;
  if (!in.account && !clockNeedsSetting(in)) return false;
  // A board that loses its clock in sleep cannot know how long it slept.
  const bool measuresSleep = in.clockChip || in.keepsClock;
  if (measuresSleep && in.secondsSinceSync < INTERVAL_S) return false;
  return sleepPolicy::wifiAllowed(in.battery, in.usbPower, in.savedWifi);
}

}  // namespace splashRule

#endif
