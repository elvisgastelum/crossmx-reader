#pragma once

#if CROSSMX_READING_STATS

#include <cstdint>

// What SNTP has done to the system clock since power-on, kept where the SNTP task writes it and the
// main task reads it. The record lives in RTC_NOINIT memory beside a magic word: deep sleep and a
// software restart keep it, a power loss clears it. The reset reason is never read.
namespace timeSource {

// The first SNTP step of a power-on: the system time before and after it.
struct Step {
  int64_t before;
  int64_t after;
};

// A consistent copy of the record, taken under the lock the SNTP task writes under.
struct Snapshot {
  uint32_t generation;  // counts every SNTP step since power-on; never restarts at 0 after deep sleep
  bool trusted;         // SNTP has set the clock since power-on
  bool hasStep;         // `step` holds the first step of this power-on
  Step step;            // unchanged by a later step
};

struct Record {
  uint32_t magic;
  uint32_t generation;
  uint8_t trusted;
  uint8_t hasStep;
  Step step;
};
namespace detail {
extern Record rtc;  // exposed so a host test can clear it like a power loss
}  // namespace detail

// Call once at boot, before SNTP can run. Clears the record when the magic word is missing.
void begin();

Snapshot snapshot();

// From the SNTP step override only, with the system time before and after the step.
void recordStep(int64_t before, int64_t after);

}  // namespace timeSource

#endif
