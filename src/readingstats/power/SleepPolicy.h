#pragma once

#if CROSSMX_READING_STATS

#include <cstdint>

// Pure decision for sleep: keep the clock running through sleep or cut the power as today, for how long, and
// whether the silent sync at a timer wake may start the radio. It reads nothing; ClockSleep.h collects the inputs.
namespace sleepPolicy {

enum class Board : uint8_t { Unsure, X4, Other };  // Unsure: detection fell back to a default. Other: the X3 included.
struct Battery {
  bool known = false;  // false: 0 mV or a failed read
  uint8_t percent = 0;
};

constexpr uint32_t NEVER = UINT32_MAX;   // no sync was ever attempted
constexpr uint8_t LOW_PERCENT = 20;      // at or below: cut
constexpr uint8_t WIFI_MIN_PERCENT = 5;  // below: no Wi-Fi
constexpr uint32_t SYNC_INTERVAL_S = 3 * 60 * 60;
constexpr uint32_t MIN_TIMER_S = 15 * 60;

struct Inputs {
  bool keepClockSetting = false;
  Board board = Board::Unsure;
  Battery battery;      // read before any radio start
  Battery radioOff;     // second reading, taken with the radio off; only needed when needsSecondReading(battery)
  bool wasLow = false;  // Decision::batteryLow of the last decision; false when there is none
  bool usbPower = false;
  bool savedWifi = false;                    // a saved network that the caller may use
  uint32_t secondsSinceSyncAttempt = NEVER;  // successful or not
};

// The defaults are "cut as today".
struct Decision {
  bool keepClock = false;  // false: sleep exactly as today, no timer
  // Hold the battery latch through sleep. False when cutting, and on USB with a low battery: unplugging cuts the power.
  bool holdLatch = false;
  uint32_t timerSeconds = 0;  // 0: no timer wake
  // The Wi-Fi rule for these readings; it sets the timer. A timer wake must ask wifiAllowed() again.
  bool wifiAllowed = false;
  bool batteryLow = false;  // the level answer to pass back as Inputs::wasLow
};

// True when the first reading is known and low, so a second one with the radio off is needed to confirm it.
bool needsSecondReading(const Battery& battery);

// A saved network is needed. USB always allows it. An unknown level is not low.
bool wifiAllowed(const Battery& battery, bool usbPower, bool savedWifi);

Decision decide(const Inputs& in);

}  // namespace sleepPolicy

#endif
