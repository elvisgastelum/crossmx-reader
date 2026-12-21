// src/main.cpp of commit 69c6f563, before "Keep clock during sleep". Compiled only by record_baseline.sh against the
// source of that commit.
#include <Arduino.h>
#include <BoardConfig.h>
#include <HalGPIO.h>
#include <HalPowerManager.h>

#include "Firmware.h"
#include "readingstats/DateFormat.h"
#include "readingstats/dating/Dating.h"
#include "readingstats/time/DeviceTime.h"
#include "readingstats/time/ManualClock.h"
#include "readingstats/time/TimeSource.h"
#include "sync/ReadingSessionLog.h"

namespace firmware {

void start() {
  BoardConfig::holdPowerRails();
  gpio.begin();
  powerManager.begin();
}

void sleep(const bool wakeOnHeldButton, bool) {
  fake_hw::op("storage");  // Storage.prepareForDeepSleep()
  powerManager.startDeepSleep(gpio, wakeOnHeldButton);
}

void bootClock() {
  // trustedtime::init() has its own test (trustedtime_sync/); the harness has no floor restore.
  timeSource::begin();
  manualClock::begin();
  dating::setPublished(onPublished);
  readingSessionLog::setRawDeviceTime(deviceTime::forSystemClockBatch);
}

void clearRtc() {
  timeSource::detail::rtc = timeSource::Record{};
  timeSource::detail::manual = timeSource::ManualRecord{};
}

bool headerDate(char* buf, const size_t size, const struct tm& date) {
  return DateFormat::formatLongDate(buf, size, static_cast<uint16_t>(date.tm_year + 1900),
                                    static_cast<uint8_t>(date.tm_mon + 1), static_cast<uint8_t>(date.tm_mday));
}

}  // namespace firmware
