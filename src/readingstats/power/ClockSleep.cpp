#if CROSSMX_READING_STATS

#include "ClockSleep.h"

#include <Arduino.h>
#include <HalGPIO.h>
#include <HalStorage.h>
#include <HalSystem.h>
#include <Logging.h>
#include <TrustedTime.h>
#include <esp_attr.h>

#include "ClockLog.h"
#include "ClockSyncRun.h"
#include "SilentSync.h"
#include "SleepPolicy.h"
#include "WakeRoute.h"
#include "WifiCredentialStore.h"
#include "readingstats/time/ClockPolicy.h"
#include "readingstats/time/TimeSource.h"
#include "readingstats/time/TimeState.h"

namespace {
// The last battery answer, for a sleep whose battery cannot be read. Any other value means not low.
constexpr uint32_t BATTERY_LOW = 0x4C574F4C;  // "LOWL"
RTC_NOINIT_ATTR uint32_t lastBattery;

// Lets the cell recover from the load before the reading that confirms a low level.
constexpr uint32_t SECOND_READING_DELAY_MS = 100;

// A silent start has not mounted the SD card yet.
bool cardWaits = false;

// The battery readings of a silent wake, taken before the radio and kept for the plan() that ends the same wake.
struct Reading {
  bool taken = false;
  sleepPolicy::Battery battery;
  sleepPolicy::Battery radioOff;
  uint16_t millivolts = 0;
};
Reading kept;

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

// Only the X4 reads its battery; no other board keeps the clock.
Reading readBatteries() {
  Reading reading;
  reading.taken = true;
  if (board() != sleepPolicy::Board::X4) return reading;
  reading.battery = readBattery(reading.millivolts);
  if (sleepPolicy::needsSecondReading(reading.battery)) {
    delay(SECOND_READING_DELAY_MS);
    reading.radioOff = readBattery(reading.millivolts);
  }
  return reading;
}

// Everything the policy needs but the saved Wi-Fi and the time since a sync, which cost more to find.
sleepPolicy::Inputs batteryInputs(const Reading& reading) {
  sleepPolicy::Inputs in;
  in.keepClockSetting = true;
  in.board = board();
  if (in.board == sleepPolicy::Board::X4) {
    in.usbPower = gpio.isUsbConnected();  // always fresh
    in.wasLow = lastBattery == BATTERY_LOW;
    in.battery = reading.battery;
    in.radioOff = reading.radioOff;
  }
  return in;
}

// A silent start has no SD card yet. The panel stays deselected and asleep.
void mountCard() {
  if (!cardWaits) return;
  cardWaits = false;
  HalPowerManager::releaseParkedPins(/*withPanel=*/false);
  if (Storage.begin()) {
    HalSystem::checkPanic();  // keeps the crash report of a silent sync that crashed
  } else {
    LOG_ERR("CLK", "No SD card, the clock log waits");
  }
}

// Only asked when it can matter: with Wi-Fi blocked or a sync not near, the answer is no.
bool savedWifi(const uint32_t secondsSinceSyncAttempt) {
  if (silentSync::blocked() || secondsSinceSyncAttempt < sleepPolicy::SYNC_INTERVAL_S - silentSync::DUE_SLACK_S) {
    return false;
  }
  mountCard();
  if (WIFI_STORE.getCredentialCount() == 0) WIFI_STORE.loadFromFile();
  return WIFI_STORE.getCredentialCount() > 0;
}

uint32_t secondsSinceAttempt() { return silentSync::secondsSinceAttempt(timeSource::snapshot(), timeState::rawTime()); }

// The power button, noted once during a silent sync so that a press ends it and a boot follows.
struct PressLatch {
  bool pressed = false;
  unsigned long at = 0;  // millis() of the press; 0 when it was there at the start
};

bool latchPress(void* context) {
  auto& latch = *static_cast<PressLatch*>(context);
  if (!latch.pressed && gpio.isPowerButtonPhysicallyPressed()) {
    latch.pressed = true;
    latch.at = millis();
  }
  return latch.pressed;
}

// Reads the battery once for this wake, then asks whether a silent sync is due. A battery that means cut ends it
// before the SD card or the saved networks are touched.
bool syncDue() {
  if (!clockPolicy::keepsClock()) return false;
  kept = readBatteries();
  sleepPolicy::Inputs in = batteryInputs(kept);
  if (in.board != sleepPolicy::Board::X4 || !sleepPolicy::decide(in).keepClock) return false;
  in.secondsSinceSyncAttempt = secondsSinceAttempt();
  in.savedWifi = savedWifi(in.secondsSinceSyncAttempt);
  const sleepPolicy::Decision decision = sleepPolicy::decide(in);
  return decision.keepClock && decision.wifiAllowed && silentSync::due(in.secondsSinceSyncAttempt) &&
         millis() < silentSync::RADIO_MS;
}

// Returns with the radio off. The result is not needed here: the next plan() reads the new time since the attempt.
void runSync(PressLatch& latch) {
  clockLog::wake();  // needs the clock and the battery from before the sync
  silentSync::started(timeState::rawTime());
  const unsigned long now = millis();
  const uint32_t left = now < silentSync::RADIO_MS ? silentSync::RADIO_MS - now : 1;
  clockSyncRun::run({.logTag = "CLK", .limitMs = left, .stop = latchPress, .stopContext = &latch});
  latchPress(&latch);
}
}  // namespace

HalPowerManager::ClockSleep clockSleep::plan(const bool bluetoothOff) {
  if (!clockPolicy::keepsClock()) return {};

  // The battery of a silent wake was read before the radio. Any other sleep reads it now.
  const Reading reading = kept.taken ? kept : readBatteries();
  kept = Reading{};
  sleepPolicy::Inputs in = batteryInputs(reading);
  const uint16_t millivolts = reading.millivolts;
  if (in.board == sleepPolicy::Board::X4) {
    in.secondsSinceSyncAttempt = secondsSinceAttempt();
    // A battery that means cut never starts Wi-Fi, so the saved networks stay unread.
    if (sleepPolicy::decide(in).keepClock) in.savedWifi = savedWifi(in.secondsSinceSyncAttempt);
  }
  const sleepPolicy::Decision decision = sleepPolicy::decide(in);
  lastBattery = decision.batteryLow ? BATTERY_LOW : 0;
  LOG_INF("CLK", "Sleep: battery %d%%, USB %d, keep clock %d, latch %d, timer %lu s",
          in.battery.known ? in.battery.percent : -1, in.usbPower, decision.keepClock, decision.holdLatch,
          static_cast<unsigned long>(decision.timerSeconds));

  if (in.board == sleepPolicy::Board::X4) {
    const sleepPolicy::Battery& last = in.radioOff.known ? in.radioOff : in.battery;
    driftLog::Reading drift;
    drift.batteryKnown = last.known;
    drift.percent = last.percent;
    drift.millivolts = millivolts;
    mountCard();
    clockLog::sleep(drift, bluetoothOff);
  }
  // Without the latch the power goes now, or when USB is unplugged.
  if (!decision.holdLatch) trustedtime::note();
  silentSync::ended();
  return {decision.keepClock, decision.holdLatch, decision.timerSeconds};
}

bool clockSleep::timerWakeBoots() {
  cardWaits = clockPolicy::keepsClock();  // with the policy off plan() mounts nothing
  kept = Reading{};
  PressLatch latch;
  wakeRoute::Route route = wakeRoute::route(/*silent=*/true, gpio.isPowerButtonPhysicallyPressed());
  if (route == wakeRoute::Route::TimerCheck && syncDue()) {
    runSync(latch);
    route = wakeRoute::route(/*silent=*/true, latch.pressed);
  }
  if (!wakeRoute::probesPanel(route)) return false;
  HalPowerManager::releaseParkedPins();
  gpio.continueAsPowerButtonWake(latch.at);
  silentSync::normalWake();
  cardWaits = false;
  kept = Reading{};
  return true;
}

#endif
