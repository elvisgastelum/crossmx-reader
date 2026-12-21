#if CROSSMX_READING_STATS

#include "ClockSleep.h"

#include <Arduino.h>
#include <HalGPIO.h>
#include <HalStorage.h>
#include <Logging.h>
#include <TrustedTime.h>
#include <esp_attr.h>

#include "ClockLog.h"
#include "SleepPolicy.h"
#include "WakeRoute.h"
#include "readingstats/time/ClockPolicy.h"

namespace {
// The last battery answer, for a sleep whose battery cannot be read. Any other value means not low.
constexpr uint32_t BATTERY_LOW = 0x4C574F4C;  // "LOWL"
RTC_NOINIT_ATTR uint32_t lastBattery;

// Lets the cell recover from the load before the reading that confirms a low level.
constexpr uint32_t SECOND_READING_DELAY_MS = 100;

sleepPolicy::Board board() {
  if (gpio.isConfirmedX4()) return sleepPolicy::Board::X4;
  return gpio.isXteinkDevice() && gpio.deviceIsX4() ? sleepPolicy::Board::Unsure : sleepPolicy::Board::Other;
}

// Keeps the voltage of the last good reading for the clock log.
sleepPolicy::Battery readBattery(uint16_t& millivolts) {
  sleepPolicy::Battery battery;
  battery.known = powerManager.readBatteryLevel(battery.percent, &millivolts);
  return battery;
}
// A timer wake has no SD card yet. The panel stays deselected and asleep.
void mountCard() {
  HalPowerManager::releaseParkedPins(/*withPanel=*/false);
  if (!Storage.begin()) LOG_ERR("CLK", "No SD card, the clock log waits");
}
}  // namespace

HalPowerManager::ClockSleep clockSleep::plan(const bool bluetoothOff) {
  if (!clockPolicy::keepsClock()) return {};

  // A timer wake starts no Wi-Fi, so savedWifi and secondsSinceSyncAttempt keep their defaults: a check every 3 hours.
  sleepPolicy::Inputs in;
  uint16_t millivolts = 0;
  in.keepClockSetting = true;
  in.board = board();
  if (in.board == sleepPolicy::Board::X4) {
    in.usbPower = gpio.isUsbConnected();
    in.wasLow = lastBattery == BATTERY_LOW;
    in.battery = readBattery(millivolts);
    if (sleepPolicy::needsSecondReading(in.battery)) {
      delay(SECOND_READING_DELAY_MS);
      in.radioOff = readBattery(millivolts);
    }
  }
  const sleepPolicy::Decision decision = sleepPolicy::decide(in);
  lastBattery = decision.batteryLow ? BATTERY_LOW : 0;
  LOG_INF("CLK", "Sleep: battery %d%%, USB %d, keep clock %d, latch %d, timer %lu s",
          in.battery.known ? in.battery.percent : -1, in.usbPower, decision.keepClock, decision.holdLatch,
          static_cast<unsigned long>(decision.timerSeconds));

  if (in.board == sleepPolicy::Board::X4) {
    const sleepPolicy::Battery& last = in.radioOff.known ? in.radioOff : in.battery;
    driftLog::Reading reading;
    reading.batteryKnown = last.known;
    reading.percent = last.percent;
    reading.millivolts = millivolts;
    if (gpio.getWakeupReason() == HalGPIO::WakeupReason::Timer) mountCard();
    clockLog::sleep(reading, bluetoothOff);
  }
  // Without the latch the power goes now, or when USB is unplugged.
  if (!decision.holdLatch) trustedtime::note();
  return {decision.keepClock, decision.holdLatch, decision.timerSeconds};
}

bool clockSleep::timerWakeBoots() {
  const wakeRoute::Route route = wakeRoute::route(/*timerWake=*/true, gpio.isPowerButtonPhysicallyPressed());
  if (!wakeRoute::probesPanel(route)) return false;
  HalPowerManager::releaseParkedPins();
  gpio.continueAsPowerButtonWake();
  return true;
}

#endif
