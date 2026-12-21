#if CROSSMX_READING_STATS

#include "ClockLog.h"

#include <Arduino.h>
#include <HalPowerManager.h>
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

// Calls visit(entry) for each sync of this power-on that has no line yet, oldest first, and moves `nextGeneration`
// and `state` on as a line would. They hold no battery values. stepLog keeps them also across a silent restart.
// When stepLog cannot be read yet, nothing is visited and they stay for the next time.
template <typename Visit>
void forEachNewSync(const uint32_t span, uint32_t& nextGeneration, driftLog::State& state, Visit visit) {
  const uint32_t generation = timeSource::snapshot().generation;
  if (generation == nextGeneration) return;
  auto steps = makeUniqueNoThrow<stepLog::Corrections>();
  if (!steps || !stepLog::load(*steps)) return;
  // Over the list, not the generations: without timeSource::begin() those can be any number.
  for (size_t i = 0; i < steps->count; ++i) {
    const timeSource::Correction& step = steps->items[i];
    if (step.span != span || step.generation < nextGeneration || step.generation >= generation) continue;
    driftLog::Reading reading;
    reading.deviceTime = step.before;
    state.lastSync = step.previousSync;  // it may have no line: with the setting off a sync leaves no correction
    visit(driftLog::sync(reading, step.after, state));
    nextGeneration = step.generation + 1;
  }
}

void addSyncs(Record& rec, const bool mayWrite) {
  forEachNewSync(rec.span, rec.nextGeneration, rec.state,
                 [&](const driftLog::Entry& entry) { add(rec.batch, entry, mayWrite); });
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
  complete(reading);
  Record& rec = record();
  if (rec.state.sleepAt != 0) add(rec.batch, driftLog::wake(reading, rec.state), bluetoothOff);
  addSyncs(rec, bluetoothOff);
  // A sync made while the setting was off has no line, but the clock was right then too.
  const timeSource::Snapshot now = timeSource::snapshot();
  if (now.synced) rec.state.lastSync = now.lastSync;
  add(rec.batch, driftLog::sleepStart(reading, rec.state), bluetoothOff);
  if (bluetoothOff) driftLog::write(rec.batch);
}

bool clockLog::summary(driftLog::Summary& out) {
  out = driftLog::Summary{};
  if (!driftLog::load(out)) {
    out = driftLog::Summary{};
    return false;
  }
  Record& rec = record();
  for (uint8_t i = 0; i < rec.batch.count; ++i) out.feed(rec.batch.entries[i]);
  // On copies: the record keeps what the next sleep has to write.
  driftLog::State state = rec.state;
  uint32_t nextGeneration = rec.nextGeneration;
  forEachNewSync(rec.span, nextGeneration, state, [&](const driftLog::Entry& entry) { out.feed(entry); });
  // A sync made while the setting was off has no line, so nobody knows how far the clock was off.
  const timeSource::Snapshot now = timeSource::snapshot();
  if (now.synced && now.lastSync > out.lastSync) {
    driftLog::Entry entry;
    entry.event = driftLog::Event::Sync;
    entry.realTime = now.lastSync;
    out.feed(entry);
  }
  return true;
}

#endif
