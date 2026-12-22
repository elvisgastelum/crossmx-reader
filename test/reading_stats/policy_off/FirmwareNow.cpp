// The current src/main.cpp, with the clock policy as setup() asks it. Compiled into PolicyOffTest.
#include <Arduino.h>
#include <BoardConfig.h>
#include <HalGPIO.h>
#include <HalPowerManager.h>

#include "Firmware.h"
#include "readingstats/ClockDisplay.h"
#include "readingstats/HeaderDate.h"
#include "readingstats/dating/Dating.h"
#include "readingstats/power/ClockLog.h"
#include "readingstats/power/ClockSleep.h"
#include "readingstats/power/SilentSync.h"
#include "readingstats/power/WakeRoute.h"
#include "readingstats/time/ClockPolicy.h"
#include "readingstats/time/DeviceTime.h"
#include "readingstats/time/ManualClock.h"
#include "readingstats/time/TimeSource.h"
#include "sync/ReadingSessionLog.h"

// ClockSleep.cpp only hands the renderer on to the sync.
class GfxRenderer {};

namespace firmware {

void sleep(const bool wakeOnHeldButton, const bool panelAwake) {
  const HalPowerManager::ClockSleep clock = clockSleep::plan(/*bluetoothOff=*/true);
  if (clock.keepClock && panelAwake) fake_hw::op("panel sleep");  // display.begin(true); display.deepSleep()
  fake_hw::op("storage");                                         // Storage.prepareForDeepSleep()
  HalPowerManager::prepareClockSleep(gpio, clock);
  powerManager.startDeepSleep(gpio, wakeOnHeldButton);
}

void start() {
  HalPowerManager::restoreLatch();
  BoardConfig::holdPowerRails();
  const bool silentStart = silentSync::begin(gpio.isTimerWake(), gpio.isCrashRestart());
  if (!silentStart) HalPowerManager::releaseParkedPins();
  gpio.begin(wakeRoute::probesPanel(wakeRoute::route(silentStart, /*powerPressed=*/false)));
  powerManager.begin();
  GfxRenderer renderer;
  if (silentStart && !clockSleep::timerWakeBoots(renderer)) sleep(/*wakeOnHeldButton=*/true, /*panelAwake=*/false);
}

void bootClock() {
  // trustedtime::init(true) has its own test (trustedtime_sync/); with the setting off it never reports a lost clock.
  // test/test_sleep_paths.py checks in main.cpp which of the two calls runs.
  timeSource::begin(/*clockLost=*/false);
  if (clockPolicy::keepsClock()) clockLog::wake();
  manualClock::begin();
  dating::setPublished(onPublished);
  readingSessionLog::setRawDeviceTime(deviceTime::forSystemClockBatch);
}

void clearRtc() {
  timeSource::detail::rtc = timeSource::Record{};
  timeSource::detail::manual = timeSource::ManualRecord{};
  timeSource::detail::pending = timeSource::PendingRecord{};
  timeSource::detail::manualStep = timeSource::ManualStepRecord{};
}

bool headerDate(char* buf, const size_t size, const struct tm& date) {
  return HeaderDate::formatText(buf, size, date, clockDisplay::dateAfterCut());
}

}  // namespace firmware
