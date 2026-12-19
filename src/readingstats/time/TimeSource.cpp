#if CROSSMX_READING_STATS

#include "TimeSource.h"

#include <Arduino.h>
#include <Logging.h>
#include <Preferences.h>
#include <esp_attr.h>
#include <esp_random.h>

namespace timeSource {

namespace {
constexpr uint32_t RTC_MAGIC = 0x5453524D;  // "MRST"
// Taken by the SNTP task (recordStep) and the main task (snapshot, begin); the copy inside is short.
portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
bool stepInProgress = false;  // under `lock`

// The next span id: a counter in NVS, so ids never repeat across power losses. Not called under the lock.
uint32_t nextSpan() {
  Preferences prefs;
  if (prefs.begin("rsspan", /*readOnly=*/false)) {
    const uint32_t span = prefs.getUInt("span", 0) + 1;
    const bool stored = prefs.putUInt("span", span) != 0;
    prefs.end();
    if (stored) return span;
  }
  // NVS cannot be opened or written: a random id keeps two power-ons apart better than a repeated one.
  LOG_ERR("TSRC", "Span counter unavailable, using a random span id");
  return esp_random();
}
}  // namespace

namespace detail {
RTC_NOINIT_ATTR Record rtc;
}  // namespace detail

void begin() {
  portENTER_CRITICAL(&lock);
  const bool powerOn = detail::rtc.magic != RTC_MAGIC;
  portEXIT_CRITICAL(&lock);
  if (!powerOn) return;

  const uint32_t span = nextSpan();  // NVS I/O, outside the lock; nothing writes the record before begin() returns
  portENTER_CRITICAL(&lock);
  detail::rtc = Record{};
  detail::rtc.magic = RTC_MAGIC;
  detail::rtc.span = span;
  portEXIT_CRITICAL(&lock);
}

Snapshot snapshot() {
  Snapshot copy;
  portENTER_CRITICAL(&lock);
  copy.span = detail::rtc.span;
  copy.generation = detail::rtc.generation;
  copy.trusted = detail::rtc.trusted != 0;
  copy.hasStep = detail::rtc.hasStep != 0;
  copy.step = detail::rtc.step;
  copy.stepping = stepInProgress;
  portEXIT_CRITICAL(&lock);
  return copy;
}

void beginStep() {
  portENTER_CRITICAL(&lock);
  stepInProgress = true;
  portEXIT_CRITICAL(&lock);
}

void recordStep(const int64_t before, const int64_t after) {
  portENTER_CRITICAL(&lock);
  stepInProgress = false;
  detail::rtc.trusted = 1;
  ++detail::rtc.generation;
  if (!detail::rtc.hasStep) {
    detail::rtc.step = Step{before, after};
    detail::rtc.hasStep = 1;
  }
  portEXIT_CRITICAL(&lock);
}

}  // namespace timeSource

#endif
