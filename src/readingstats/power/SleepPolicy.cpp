#if CROSSMX_READING_STATS

#include "SleepPolicy.h"

namespace sleepPolicy {

bool needsSecondReading(const Battery& battery) { return battery.known && battery.percent <= LOW_PERCENT; }

bool wifiAllowed(const Battery& battery, const bool usbPower, const bool savedWifi) {
  if (!savedWifi) return false;
  if (usbPower) return true;
  if (!battery.known) return true;
  return battery.percent >= WIFI_MIN_PERCENT;
}

Decision decide(const Inputs& in) {
  Decision d;

  // Low needs a known first reading; the radio-off reading confirms or clears it. Anything else keeps the last answer.
  bool confirmedLow = false;
  if (needsSecondReading(in.battery) && in.radioOff.known) {
    confirmedLow = in.radioOff.percent <= LOW_PERCENT;
    d.batteryLow = confirmedLow;
  } else if (in.battery.known && !needsSecondReading(in.battery)) {
    d.batteryLow = false;
  } else {
    d.batteryLow = in.wasLow;
  }

  if (!in.keepClockSetting || in.board != Board::X4) return d;
  if (!in.usbPower && confirmedLow) return d;

  d.keepClock = true;
  d.holdLatch = in.usbPower ? !d.batteryLow : true;
  d.wifiAllowed = wifiAllowed(in.battery, in.usbPower, in.savedWifi);

  const bool overdue = in.secondsSinceSyncAttempt >= SYNC_INTERVAL_S;  // NEVER is overdue too
  if (!overdue) {
    const uint32_t remaining = SYNC_INTERVAL_S - in.secondsSinceSyncAttempt;
    d.timerSeconds = remaining > MIN_TIMER_S ? remaining : MIN_TIMER_S;
  } else {
    d.timerSeconds = d.wifiAllowed ? MIN_TIMER_S : SYNC_INTERVAL_S;
  }
  return d;
}

}  // namespace sleepPolicy

#endif
