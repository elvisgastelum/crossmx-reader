#if CROSSMX_READING_STATS

#include "TimeSource.h"

#include <Arduino.h>
#include <Logging.h>
#include <Preferences.h>
#include <esp_attr.h>
#include <esp_random.h>

namespace timeSource {

namespace {
// "MRS2". Change it whenever Record changes, so bytes of an older layout read as no record.
constexpr uint32_t RTC_MAGIC = 0x3253524D;
constexpr uint32_t MANUAL_MAGIC = 0x4C4E414D;       // "MANL"
constexpr uint32_t PENDING_MAGIC = 0x31504353;      // "SCP1"
constexpr uint32_t MANUAL_STEP_MAGIC = 0x3153434D;  // "MCS1"
// Taken by the SNTP task (recordStep) and the main task (snapshot, begin); the copy inside is short.
portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
bool stepInProgress = false;  // under `lock`
}  // namespace

namespace detail {
RTC_NOINIT_ATTR Record rtc;
RTC_NOINIT_ATTR ManualRecord manual;
RTC_NOINIT_ATTR PendingRecord pending;
RTC_NOINIT_ATTR ManualStepRecord manualStep;
}  // namespace detail

uint32_t nextId(const char* space, const char* key) {
  Preferences prefs;
  if (prefs.begin(space, /*readOnly=*/false)) {
    const uint32_t id = prefs.getUInt(key, 0) + 1;
    const bool stored = prefs.putUInt(key, id) != 0;
    prefs.end();
    if (stored) return id;
  }
  // NVS cannot be opened or written: a random id keeps two of them apart better than a repeated one.
  LOG_ERR("TSRC", "Counter %s unavailable, using a random id", key);
  return esp_random();
}

void begin(const bool clockLost) {
  portENTER_CRITICAL(&lock);
  const bool memoryLost = detail::rtc.magic != RTC_MAGIC;
  portEXIT_CRITICAL(&lock);
  if (!memoryLost && !clockLost) return;

  const uint32_t span =
      nextId("rsspan", "span");  // NVS I/O, outside the lock; nothing writes the record before begin() returns
  portENTER_CRITICAL(&lock);
  detail::rtc = Record{};
  detail::rtc.magic = RTC_MAGIC;
  detail::rtc.span = span;
  detail::manual = ManualRecord{};
  // Unsaved corrections name their own span, so a lost clock alone leaves them.
  if (clockPolicy::keepsClock() && memoryLost) detail::pending = PendingRecord{};
  detail::manualStep = ManualStepRecord{};
  portEXIT_CRITICAL(&lock);
}

Snapshot snapshot() {
  Snapshot copy;
  portENTER_CRITICAL(&lock);
  copy.span = detail::rtc.span;
  copy.generation = detail::rtc.generation;
  copy.synced = detail::rtc.synced != 0;
  copy.hasStep = detail::rtc.hasStep != 0;
  copy.step = detail::rtc.step;
  copy.lastSync = detail::rtc.lastSync;
  copy.stepping = stepInProgress;
  portEXIT_CRITICAL(&lock);
  return copy;
}

void beginStep() {
  portENTER_CRITICAL(&lock);
  stepInProgress = true;
  portEXIT_CRITICAL(&lock);
}

namespace {
// Under `lock`, before the record moves on. A full queue keeps the oldest: those hold the long drifts, and a sync
// repeated while the card cannot be written adds seconds.
void queueCorrection(const int64_t before, const int64_t after) {
  PendingRecord& queue = detail::pending;
  if (queue.magic != PENDING_MAGIC || queue.count > MAX_PENDING) {
    queue.magic = PENDING_MAGIC;
    queue.count = 0;
  }
  if (queue.count == MAX_PENDING) return;
  queue.items[queue.count++] =
      Correction{detail::rtc.span, detail::rtc.generation, detail::rtc.lastSync, before, after};
}
}  // namespace

void recordStep(const int64_t before, const int64_t after) {
  const bool keepsClock = clockPolicy::keepsClock();
  portENTER_CRITICAL(&lock);
  stepInProgress = false;
  if (keepsClock) queueCorrection(before, after);
  const ManualRecord& m = detail::manual;
  if (m.magic == MANUAL_MAGIC && m.span == detail::rtc.span && m.stepGeneration == detail::rtc.generation) {
    detail::manualStep = ManualStepRecord{MANUAL_STEP_MAGIC, m.offsetGeneration, Step{before, after}};
  }
  detail::rtc.synced = 1;
  detail::rtc.lastSync = after;
  ++detail::rtc.generation;
  if (!detail::rtc.hasStep) {
    detail::rtc.step = Step{before, after};
    detail::rtc.hasStep = 1;
  }
  portEXIT_CRITICAL(&lock);
}

size_t pendingCorrections(Correction* out) {
  portENTER_CRITICAL(&lock);
  const PendingRecord& queue = detail::pending;
  const size_t count = queue.magic == PENDING_MAGIC && queue.count <= MAX_PENDING ? queue.count : 0;
  for (size_t i = 0; i < count; ++i) out[i] = queue.items[i];
  portEXIT_CRITICAL(&lock);
  return count;
}

bool hasPendingCorrections() {
  portENTER_CRITICAL(&lock);
  const bool any = detail::pending.magic == PENDING_MAGIC && detail::pending.count > 0;
  portEXIT_CRITICAL(&lock);
  return any;
}

void dropCorrections(const size_t count) {
  portENTER_CRITICAL(&lock);
  PendingRecord& queue = detail::pending;
  if (queue.magic == PENDING_MAGIC && count <= queue.count && queue.count <= MAX_PENDING) {
    for (size_t i = count; i < queue.count; ++i) queue.items[i - count] = queue.items[i];
    queue.count -= count;
  }
  portEXIT_CRITICAL(&lock);
}

bool setManual(const int64_t offset, const uint32_t offsetGeneration, const uint32_t stepGeneration) {
  portENTER_CRITICAL(&lock);
  const bool ok = !stepInProgress && detail::rtc.generation == stepGeneration;
  if (ok) {
    detail::manual = ManualRecord{MANUAL_MAGIC, detail::rtc.span, stepGeneration, offsetGeneration, offset};
  }
  portEXIT_CRITICAL(&lock);
  return ok;
}

bool manual(Manual& out) {
  portENTER_CRITICAL(&lock);
  const ManualRecord& m = detail::manual;
  const bool ok = m.magic == MANUAL_MAGIC && m.span == detail::rtc.span && m.stepGeneration == detail::rtc.generation &&
                  !stepInProgress;
  if (ok) out = Manual{m.offset, m.offsetGeneration, m.stepGeneration};
  portEXIT_CRITICAL(&lock);
  return ok;
}

bool manualOfSpan(Manual& out) {
  portENTER_CRITICAL(&lock);
  const ManualRecord& m = detail::manual;
  const bool ok = m.magic == MANUAL_MAGIC && m.span == detail::rtc.span;
  if (ok) out = Manual{m.offset, m.offsetGeneration, m.stepGeneration};
  portEXIT_CRITICAL(&lock);
  return ok;
}

bool manualStep(const uint32_t offsetGeneration, Step& out) {
  portENTER_CRITICAL(&lock);
  const ManualStepRecord& record = detail::manualStep;
  const bool ok = record.magic == MANUAL_STEP_MAGIC && record.offsetGeneration == offsetGeneration;
  if (ok) out = record.step;
  portEXIT_CRITICAL(&lock);
  return ok;
}

void clearManual() {
  portENTER_CRITICAL(&lock);
  detail::manual = ManualRecord{};
  portEXIT_CRITICAL(&lock);
}

}  // namespace timeSource

#endif
