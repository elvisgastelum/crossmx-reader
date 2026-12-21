#if CROSSMX_READING_STATS && FREEINK_DEVICE_X4

#include "SplashRun.h"

#include <Arduino.h>
#include <HalGPIO.h>
#include <HalPowerManager.h>
#include <HalStorage.h>
#include <Logging.h>
#include <esp_attr.h>

#include <algorithm>
#include <type_traits>

#include "SleepPolicy.h"
#include "SplashRule.h"
#include "WifiCredentialStore.h"
#include "readingstats/dating/Dating.h"
#include "readingstats/time/ClockPolicy.h"
#include "readingstats/time/TimeSource.h"
#include "readingstats/time/TimeState.h"

namespace splashRun {

namespace {
// Change it whenever Record changes: bytes of an older layout then read as no record.
constexpr uint32_t RECORD_MAGIC = 0x31505353;  // "SSP1"
static_assert(std::is_trivially_copyable_v<Record>, "it lives in raw RTC memory");

constexpr uint8_t MARKER_VERSION = 1;

// NEVER when there is no record, a power loss started a new span, or the clock was set back since.
uint32_t secondsSinceAttempt() {
  const Record& rec = detail::rtc;
  if (rec.magic != RECORD_MAGIC || rec.span != timeSource::snapshot().span) return sleepPolicy::NEVER;
  const int64_t age = timeState::rawTime() - rec.lastAttempt;
  if (age < 0) return sleepPolicy::NEVER;
  return static_cast<uint32_t>(std::min<int64_t>(age, sleepPolicy::NEVER - 1));
}

bool savedWifi() {
  if (WIFI_STORE.getCredentialCount() == 0) WIFI_STORE.loadFromFile();
  return WIFI_STORE.getCredentialCount() > 0;
}

bool writeMarker() {
  Storage.mkdir("/.crosspoint");
  HalFile file = Storage.open(MARKER_PATH, O_WRONLY | O_CREAT | O_TRUNC);
  if (!file) return false;
  const bool wrote = file.write(&MARKER_VERSION, 1) == 1;
  const bool closed = file.close();
  if (wrote && closed) return true;
  Storage.remove(MARKER_PATH);
  return false;
}
}  // namespace

namespace detail {
RTC_NOINIT_ATTR Record rtc;
}  // namespace detail

bool takeMarker() {
  if (!clockPolicy::keepsClock()) return false;
  if (!Storage.exists(MARKER_PATH)) return false;
  Storage.remove(MARKER_PATH);
  return true;
}

bool start(const bool userWake) {
  if (!clockPolicy::keepsClock()) return false;

  // The cheap inputs first: the saved networks and the battery are read only when the rest says yes.
  splashRule::Inputs in;
  in.userWake = userWake;
  in.keepClockSetting = true;
  in.board = clockPolicy::board();
  in.time = timeState::now().state;
  in.secondsSinceAttempt = secondsSinceAttempt();
  in.savedWifi = true;
  if (!splashRule::shows(in)) return false;

  in.savedWifi = savedWifi();
  in.battery.known = powerManager.readBatteryLevel(in.battery.percent);
  in.usbPower = gpio.isUsbConnected();
  if (!splashRule::shows(in)) return false;

  if (!writeMarker()) {
    LOG_ERR("CLK", "Splash marker not written, no splash");
    return false;
  }
  detail::rtc = Record{RECORD_MAGIC, timeSource::snapshot().span, timeState::rawTime()};
  return true;
}

clockSyncRun::Result sync(const uint32_t startedAt, const wifiJoin::StopFn stop, void* const stopContext,
                          const bool keepRadio) {
  const uint32_t spent = static_cast<uint32_t>(millis()) - startedAt;
  if (spent >= LIMIT_MS) return clockSyncRun::Result::TIME_LIMIT;
  const clockSyncRun::Result result = clockSyncRun::run({.logTag = "CLK",
                                                         .limitMs = LIMIT_MS - spent,
                                                         .timeWaitMs = TIME_WAIT_MS,
                                                         .stop = stop,
                                                         .stopContext = stopContext,
                                                         .keepRadio = keepRadio});
  // With the radio off the SD card is free for the dating; with keepRadio the dating runs with Wi-Fi up, as Sync On
  // Sleep does.
  if (result == clockSyncRun::Result::SYNCED) dating::dateAndPublish(DATING_PASSES);
  return result;
}

void ended() {
  if (Storage.exists(MARKER_PATH)) Storage.remove(MARKER_PATH);
}

}  // namespace splashRun

#endif
