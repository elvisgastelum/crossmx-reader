#if CROSSMX_READING_STATS

#include "NetworkTime.h"

#include <Arduino.h>
#include <TrustedTime.h>
#include <esp_sntp.h>

#include "TimeSource.h"
#include "TimeState.h"

namespace networkTime {

namespace {
constexpr unsigned long POLL_MS = 50;
}  // namespace

void request() {
  // sntp_restart() does nothing while SNTP is off, and startSync() does nothing while it is on.
  if (esp_sntp_enabled()) {
    esp_sntp_restart();
  } else {
    trustedtime::startSync();
  }
}

bool needed() { return !timeSource::snapshot().trustedAt(timeState::rawTime()); }

Wait waitForNewStep(const uint32_t timeoutMs, const StopFn stop, void* const stopContext) {
  const uint32_t start = timeSource::snapshot().generation;
  request();

  const unsigned long began = millis();
  bool retried = false;
  while (true) {
    if (stop && stop(stopContext)) return timeSource::snapshot().generation != start ? Wait::ARRIVED : Wait::STOPPED;
    delay(POLL_MS);
    if (timeSource::snapshot().generation != start) return Wait::ARRIVED;
    const unsigned long elapsed = millis() - began;
    if (elapsed >= timeoutMs) return Wait::TIMED_OUT;
    if (!retried && elapsed >= RETRY_MS) {
      retried = true;
      request();
    }
  }
}

}  // namespace networkTime

#endif
