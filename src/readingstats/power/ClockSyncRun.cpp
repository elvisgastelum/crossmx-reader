#if CROSSMX_READING_STATS

#include "ClockSyncRun.h"

#include <Arduino.h>
#include <Logging.h>
#include <WiFi.h>

#include <algorithm>

#include "readingstats/time/NetworkTime.h"
#include "readingstats/time/StepLog.h"

namespace clockSyncRun {

namespace {
Result attempt(const Options& options, const unsigned long began) {
  wifiJoin::Options join{.pick = wifiJoin::Pick::SCAN_ALWAYS,
                         .logTag = options.logTag,
                         .limitMs = options.limitMs,
                         .stop = options.stop,
                         .stopContext = options.stopContext};
  switch (wifiJoin::join(join)) {
    case wifiJoin::Result::JOINED:
      break;
    case wifiJoin::Result::NO_NETWORK:
      return Result::NO_NETWORK;
    case wifiJoin::Result::FAILED:
      return Result::JOIN_FAILED;
    case wifiJoin::Result::STOPPED:
      return Result::STOPPED;
    case wifiJoin::Result::TIME_LIMIT:
      return Result::TIME_LIMIT;
  }

  uint32_t waitMs = options.timeWaitMs;
  if (options.limitMs != 0) {
    const uint32_t spent = static_cast<uint32_t>(millis() - began);
    if (spent >= options.limitMs) return Result::TIME_LIMIT;
    waitMs = std::min(waitMs, options.limitMs - spent);
  }
  switch (networkTime::waitForNewStep(waitMs, options.stop, options.stopContext)) {
    case networkTime::Wait::ARRIVED:
      return Result::SYNCED;
    case networkTime::Wait::STOPPED:
      return Result::STOPPED;
    case networkTime::Wait::TIMED_OUT:
      break;
  }
  return waitMs < options.timeWaitMs ? Result::TIME_LIMIT : Result::NO_TIME;
}
}  // namespace

void radioOff() {
  if (WiFi.getMode() != WIFI_MODE_NULL) {
    WiFi.disconnect(true);
    WiFi.mode(WIFI_OFF);
  }
}

Result run(const Options& options) {
  const unsigned long began = millis();
  const Result result = attempt(options, began);

  // The radio goes first: the SD card write below must not run beside it.
  if (!(options.keepRadio && result == Result::SYNCED)) radioOff();
  // Also after a result without a step: one that came in late is still queued.
  stepLog::save();
  LOG_INF(options.logTag, "Clock sync result %d after %lu ms", static_cast<int>(result),
          static_cast<unsigned long>(millis() - began));
  return result;
}

}  // namespace clockSyncRun

#endif
