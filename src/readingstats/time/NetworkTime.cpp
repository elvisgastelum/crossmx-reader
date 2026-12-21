#if CROSSMX_READING_STATS

#include "NetworkTime.h"

#include <Arduino.h>
#include <TrustedTime.h>
#include <esp_sntp.h>

#include "TimeSource.h"

namespace networkTime {

namespace {
constexpr unsigned long POLL_MS = 50;

// Restarts SNTP, then waits for the generation to move past `start`. It asks once more after RETRY_MS.
Wait restartAndWait(const timeSource::Snapshot& start, const uint32_t timeoutMs) {
  request();

  const unsigned long began = millis();
  bool retried = false;
  while (true) {
    delay(POLL_MS);
    const timeSource::Snapshot now = timeSource::snapshot();
    if (now.generation != start.generation || (now.hasStep && !start.hasStep)) return Wait::ARRIVED;
    const unsigned long elapsed = millis() - began;
    if (elapsed >= timeoutMs) return Wait::TIMED_OUT;
    if (!retried && elapsed >= RETRY_MS) {
      retried = true;
      request();
    }
  }
}
}  // namespace

void request() {
  // sntp_restart() does nothing while SNTP is off, and startSync() does nothing while it is on.
  if (esp_sntp_enabled()) {
    esp_sntp_restart();
  } else {
    trustedtime::startSync();
  }
}

bool needed() { return !timeSource::snapshot().hasStep; }

Wait waitForStep(const uint32_t timeoutMs) {
  const timeSource::Snapshot start = timeSource::snapshot();
  if (start.hasStep) return Wait::TRUSTED;
  return restartAndWait(start, timeoutMs);
}

Wait waitForNewStep(const uint32_t timeoutMs) { return restartAndWait(timeSource::snapshot(), timeoutMs); }

}  // namespace networkTime

#endif
