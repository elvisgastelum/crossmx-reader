#if CROSSMX_READING_STATS

#include "TimeSource.h"

#include <Arduino.h>
#include <esp_attr.h>

namespace timeSource {

namespace {
constexpr uint32_t RTC_MAGIC = 0x5453524D;  // "MRST"
// Taken by the SNTP task (recordStep) and the main task (snapshot, begin); the copy inside is short.
portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
}  // namespace

namespace detail {
RTC_NOINIT_ATTR Record rtc;
}  // namespace detail

void begin() {
  portENTER_CRITICAL(&lock);
  if (detail::rtc.magic != RTC_MAGIC) {
    detail::rtc = Record{};
    detail::rtc.magic = RTC_MAGIC;
  }
  portEXIT_CRITICAL(&lock);
}

Snapshot snapshot() {
  Snapshot copy;
  portENTER_CRITICAL(&lock);
  copy.generation = detail::rtc.generation;
  copy.trusted = detail::rtc.trusted != 0;
  copy.hasStep = detail::rtc.hasStep != 0;
  copy.step = detail::rtc.step;
  portEXIT_CRITICAL(&lock);
  return copy;
}

void recordStep(const int64_t before, const int64_t after) {
  portENTER_CRITICAL(&lock);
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
