#if CROSSMX_READING_STATS

#include "NetworkTime.h"

#include <Arduino.h>
#include <TrustedTime.h>
#include <esp_sntp.h>

#include "TimeSource.h"

namespace networkTime {

namespace {
constexpr unsigned long POLL_MS = 50;
}

bool needed() { return !timeSource::snapshot().hasStep; }

Wait waitForStep(const uint32_t timeoutMs) {
  const timeSource::Snapshot start = timeSource::snapshot();
  if (start.hasStep) return Wait::TRUSTED;

  // sntp_restart() does nothing while SNTP is off, and startSync() does nothing while it is on.
  if (esp_sntp_enabled()) {
    esp_sntp_restart();
  } else {
    trustedtime::startSync();
  }

  const unsigned long began = millis();
  while (true) {
    delay(POLL_MS);
    const timeSource::Snapshot now = timeSource::snapshot();
    if (now.hasStep || now.generation != start.generation) return Wait::ARRIVED;
    if (millis() - began >= timeoutMs) return Wait::TIMED_OUT;
  }
}

}  // namespace networkTime

#endif
