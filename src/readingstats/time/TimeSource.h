#pragma once

#if CROSSMX_READING_STATS

#include <cstddef>
#include <cstdint>

#include "ClockPolicy.h"

// The power-on span the system clock belongs to, and what SNTP has done to it, kept where the SNTP
// task writes it and the main task reads it. A span is one power-on: deep sleep and a software restart
// continue it, a power loss starts a new one. The record lives in RTC_NOINIT memory beside a magic word,
// and the span id comes from a counter in NVS bumped only when the magic word is missing. The reset
// reason is never read, and neither is the clock: on a never-synced X4 every deep-sleep wake looks like
// a cold boot to time(), but the clock kept running.
namespace timeSource {

// The first SNTP step of a power-on: the system time before and after it.
struct Step {
  int64_t before;
  int64_t after;
};

// A consistent copy of the record, taken under the lock the SNTP task writes under.
struct Snapshot {
  uint32_t span;        // names this power-on; the same across deep sleep, new after a power loss
  uint32_t generation;  // counts every SNTP step since power-on; never restarts at 0 after deep sleep
  bool synced;          // SNTP has set the clock this power-on; whether it is still trusted is trustedAt()
  bool hasStep;         // `step` holds the first step of this power-on
  bool stepping;        // a step is under way: the clock may be set and the record not yet
  Step step;            // unchanged by a later step
  int64_t lastSync;     // network time of the latest step; 0 before the first

  // The raw clock `rawNow` is trusted network time: a step happened and, when the clock keeps running in sleep,
  // the last one is less than clockPolicy::TRUST_S old.
  bool trustedAt(const int64_t rawNow) const {
    return synced && clockPolicy::syncTrusted(clockPolicy::keepsClock(), lastSync, rawNow);
  }
};

// Change RTC_MAGIC (TimeSource.cpp) whenever this struct changes: bytes of an older layout then read as no record.
struct Record {
  uint32_t magic;
  uint32_t span;
  uint32_t generation;
  uint8_t synced;
  uint8_t hasStep;
  Step step;
  int64_t lastSync;
};

// One SNTP step as dating needs it: it ends step generation `generation` of `span`, so it corrects the sessions
// stamped in that generation.
struct Correction {
  uint32_t span;
  uint32_t generation;   // Snapshot::generation before the step
  int64_t previousSync;  // network time of the step before it; 0 for the first of the power-on
  int64_t before;
  int64_t after;
};

// Corrections the main task has not saved yet (stepLog::save), queued by recordStep() while the clock keeps running
// in sleep. In its own RTC_NOINIT block with its own magic word, so the span record keeps its layout.
constexpr size_t MAX_PENDING = 8;
struct PendingRecord {
  uint32_t magic;
  uint32_t count;
  Correction items[MAX_PENDING];
};

// A manual clock offset over raw time() (manualClock), kept beside the record in its own RTC_NOINIT block with
// its own magic word, so the span record keeps its layout. It belongs to the span and the step generation it was
// set in: a power loss (new span) or any SNTP step (new generation) makes it void, checked under the same lock
// recordStep() writes under.
struct ManualRecord {
  uint32_t magic;
  uint32_t span;
  uint32_t stepGeneration;    // Snapshot::generation when it was set
  uint32_t offsetGeneration;  // names this manual setting (heldSessions::Held::manualGeneration)
  int64_t offset;             // manual UTC minus time() when it was set
};

// The first step after a manual setting, which checks it. In its own block, so ManualRecord keeps its layout.
struct ManualStepRecord {
  uint32_t magic;
  uint32_t offsetGeneration;  // the setting it checks
  Step step;
};

struct Manual {
  int64_t offset;
  uint32_t offsetGeneration;
  uint32_t stepGeneration;  // Snapshot::generation when it was set
};

namespace detail {
extern Record rtc;                   // exposed so a host test can clear it like a power loss
extern ManualRecord manual;          // cleared by begin() on a power-on
extern ManualStepRecord manualStep;  // cleared with it
extern PendingRecord pending;        // cleared by begin() only when RTC memory was lost
}  // namespace detail

// Call once at boot, before SNTP can run. When the magic word is missing (a power-on) or the clock was lost
// (trustedtime::init(true) said so) it clears the record and the manual offset and starts a new span.
void begin(bool clockLost = false);

Snapshot snapshot();

// From the SNTP step override only, before it sets the clock. Until recordStep() the snapshot says `stepping`,
// so a reader that pairs time() with the record can tell a clock set but not yet recorded. Held in RAM: a
// step cut short by a reset leaves nothing behind.
void beginStep();

// From the SNTP step override only, with the system time before and after the step.
void recordStep(int64_t before, int64_t after);

// Copies the queued corrections, oldest first, and returns how many. `out` has room for MAX_PENDING. Any task.
size_t pendingCorrections(Correction* out);

bool hasPendingCorrections();

// Drops the `count` oldest queued corrections: they are saved. Main task.
void dropCorrections(size_t count);

// The next id of the NVS counter `key` in namespace `space`: stored incremented, so ids never repeat across power
// losses (random when NVS fails). NVS I/O: main task only, never under a lock.
uint32_t nextId(const char* space, const char* key);

// Stores a manual offset tied to this span and to `stepGeneration`. False, storing nothing, when a step is under
// way or the generation moved since the caller read it. The caller checked that the clock was not trusted at that
// generation; any later step moves the generation, so equality is enough.
bool setManual(int64_t offset, uint32_t offsetGeneration, uint32_t stepGeneration);

// The stored manual offset while it is still tied to this span and generation and no step is under way.
bool manual(Manual& out);

// The manual record of this span, whatever step generation it was set in: it waits for its check after a step.
// False when none. A step under way does not hide it: the check is still pending.
bool manualOfSpan(Manual& out);

// The first step after the manual setting `offsetGeneration`. False when none is known.
bool manualStep(uint32_t offsetGeneration, Step& out);

void clearManual();

}  // namespace timeSource

#endif
