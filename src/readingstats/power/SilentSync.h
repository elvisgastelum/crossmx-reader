#pragma once

#if CROSSMX_READING_STATS

#include <cstdint>

#include "readingstats/time/TimeSource.h"

// When a silent clock sync at a timer wake is due, and what a crash in one leaves behind. It reads no hardware and
// starts no radio; ClockSleep.cpp asks it and does the work. The state lives in RTC memory, so it survives deep
// sleep and a restart, not a power loss. With the clock policy off no function here reads or writes it.
namespace silentSync {

// From the wake: the join and the wait end here. A silent wake may take 30 s; the rest is for the radio stop and the
// SD card.
constexpr uint32_t RADIO_MS = 28000;
// The timer and the clock may disagree a little after 3 hours. Without it a wake seconds too early would wait
// another 15 minutes.
constexpr uint32_t DUE_SLACK_S = 5 * 60;

// Plain: RTC memory is not constructed.
struct Record {
  uint32_t magic;
  uint8_t attempted;    // a sync was tried at lastAttempt
  uint8_t running;      // a silent wake that started a sync has not ended
  uint8_t blocked;      // a silent sync crashed: no Wi-Fi until a normal wake
  int64_t lastAttempt;  // raw clock, successful or not
};

namespace detail {
extern Record rtc;  // exposed so a host test can clear it
}  // namespace detail

// First thing at every start. True when the start is silent: the sleep timer, or the restart after a crash in a
// silent sync (it must sleep again).
bool begin(bool timerWake, bool crashRestart);

// A power press turned the silent start into a normal boot: from here a crash is an ordinary one.
void normalWake();

// True after a crash in a silent sync, until the next normal wake: no Wi-Fi.
bool blocked();

// Seconds since the last attempt or the last successful sync, whichever is newer; a screen's sync counts too.
// A difference below 0 (the clock was set back since) is ignored. sleepPolicy::NEVER when there is none.
uint32_t secondsSinceAttempt(const timeSource::Snapshot& clock, int64_t rawNow);

bool due(uint32_t secondsSinceAttempt);

// Right before the radio starts.
void started(int64_t rawNow);
// Last before the sleep, after the SD writes: a crash in those counts as one of the sync.
void ended();

}  // namespace silentSync

#endif
