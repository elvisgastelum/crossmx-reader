#if CROSSMX_READING_STATS

#include "ClockLog.h"

#include <Arduino.h>
#include <HalGPIO.h>
#include <HalPowerManager.h>
#include <HalStorage.h>
#include <Logging.h>
#include <Memory.h>
#include <esp_attr.h>
#include <esp_private/esp_clk.h>

#include <algorithm>
#include <ctime>
#include <type_traits>

#include "readingstats/time/StepLog.h"
#include "readingstats/time/TimeSource.h"

namespace {
// Change it whenever Record changes: bytes of an older layout then read as no record.
constexpr uint32_t RECORD_MAGIC = 0x434C4731;  // "1GLC"

struct Record {
  uint32_t magic;
  uint32_t span;            // the power-on it belongs to
  uint32_t nextGeneration;  // the first step generation whose sync has no line yet
  driftLog::State state;
  driftLog::Batch batch;
};
static_assert(std::is_trivially_copyable_v<Record>, "it lives in raw RTC memory");

// Raw bytes: a Record object would be cleared by its constructor at every start.
alignas(Record) RTC_NOINIT_ATTR uint8_t memory[sizeof(Record)];

// The record of this power-on. A power loss or a lost clock starts a new span, and with it a new record.
Record& record() {
  Record& stored = *reinterpret_cast<Record*>(memory);
  const uint32_t span = timeSource::snapshot().span;
  if (stored.magic != RECORD_MAGIC || stored.span != span || stored.batch.count > driftLog::MAX_ENTRIES) {
    stored = Record{RECORD_MAGIC, span, 0, {}, {}};
  }
  return stored;
}

void complete(driftLog::Reading& reading) {
  reading.deviceTime = static_cast<int64_t>(time(nullptr));
  reading.celsius = temperatureRead();
  reading.slowClockCal = esp_clk_slowclk_cal_get();
}

void add(driftLog::Batch& batch, const driftLog::Entry& entry, const bool mayWrite) {
  if (batch.add(entry)) return;
  // More lines than one write holds: many syncs, or a card that failed before.
  if (!mayWrite || driftLog::write(batch) != driftLog::WriteResult::Written || !batch.add(entry)) {
    LOG_ERR("CLK", "Clock log full, a line is lost");
  }
}

// The syncs of this power-on are kept by stepLog, also across a silent restart. They hold no battery values.
void addSyncs(Record& rec, const bool mayWrite) {
  const uint32_t generation = timeSource::snapshot().generation;
  if (generation == rec.nextGeneration) return;
  auto steps = makeUniqueNoThrow<stepLog::Corrections>();
  if (!steps || !stepLog::load(*steps)) return;  // they stay for the next sleep
  for (uint32_t i = rec.nextGeneration; i < generation; ++i) {
    const timeSource::Correction* step = steps->find(rec.span, i);
    if (step == nullptr) continue;
    driftLog::Reading reading;
    reading.deviceTime = step->before;
    add(rec.batch, driftLog::sync(reading, step->after, rec.state), mayWrite);
  }
  rec.nextGeneration = generation;
}
}  // namespace

void clockLog::wake() {
  Record& rec = record();
  if (rec.state.sleepAt == 0) return;
  driftLog::Reading reading;
  reading.batteryKnown = powerManager.readBatteryLevel(reading.percent, &reading.millivolts);
  complete(reading);
  add(rec.batch, driftLog::wake(reading, rec.state), /*mayWrite=*/false);
}

void clockLog::sleep(driftLog::Reading reading, const bool bluetoothOff) {
  if (gpio.getWakeupReason() == HalGPIO::WakeupReason::Timer) {
    HalPowerManager::releaseParkedPins(/*withPanel=*/false);
    if (!Storage.begin()) LOG_ERR("CLK", "No SD card, the clock log waits");
  }
  complete(reading);
  Record& rec = record();
  if (rec.state.sleepAt != 0) add(rec.batch, driftLog::wake(reading, rec.state), bluetoothOff);
  addSyncs(rec, bluetoothOff);
  add(rec.batch, driftLog::sleepStart(reading, rec.state), bluetoothOff);
  if (bluetoothOff) driftLog::write(rec.batch);
}

#endif
