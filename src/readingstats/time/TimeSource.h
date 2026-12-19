#pragma once

#if CROSSMX_READING_STATS

#include <cstdint>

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
  bool trusted;         // SNTP has set the clock since power-on
  bool hasStep;         // `step` holds the first step of this power-on
  bool stepping;        // a step is under way: the clock may be set and the record not yet
  Step step;            // unchanged by a later step
};

struct Record {
  uint32_t magic;
  uint32_t span;
  uint32_t generation;
  uint8_t trusted;
  uint8_t hasStep;
  Step step;
};
namespace detail {
extern Record rtc;  // exposed so a host test can clear it like a power loss
}  // namespace detail

// Call once at boot, before SNTP can run. When the magic word is missing (a power-on) it clears the
// record and starts a new span.
void begin();

Snapshot snapshot();

// From the SNTP step override only, before it sets the clock. Until recordStep() the snapshot says `stepping`,
// so a reader that pairs time() with the record can tell a clock set but not yet recorded. Held in RAM: a
// step cut short by a reset leaves nothing behind.
void beginStep();

// From the SNTP step override only, with the system time before and after the step.
void recordStep(int64_t before, int64_t after);

}  // namespace timeSource

#endif
