#pragma once

#if CROSSMX_READING_STATS

#include <cstdint>

#include "readingstats/time/TimeSource.h"

// When the silent sync of a timer wake is due, and what a crash in a silent wake leaves behind. It reads no
// hardware and starts no radio; ClockSleep.cpp asks it and does the work. The state lives in RTC memory, so it survives
// deep sleep and a restart, not a power loss. With the clock policy off nothing creates it; the
// marks of an existing record are still cleared.
namespace silentSync {

// From the wake: no step of the sync starts later, and a running request is cut here. The rest of the 30 s that a
// silent wake may take is for the radio stop and the SD card.
constexpr uint32_t RADIO_MS = 28000;
// The timer and the clock may disagree a little after 3 hours. Without it a wake seconds too early would wait
// another 15 minutes.
constexpr uint32_t DUE_SLACK_S = 5 * 60;

// Plain: RTC memory is not constructed.
struct Record {
  uint32_t magic;
  uint8_t attempted;    // a sync was tried at lastAttempt
  uint8_t running;      // a silent wake has not ended
  uint8_t blocked;      // a silent wake crashed: no Wi-Fi until a normal wake
  int64_t lastAttempt;  // raw clock, successful or not
};

namespace detail {
extern Record rtc;  // exposed so a host test can clear it
}  // namespace detail

// First thing at every start, before gpio.begin(): the board is not known yet, so it cannot ask the clock policy and
// decides from its record alone. True when the start is silent: the sleep timer, or the restart after a crash in a
// silent wake (it must sleep again). A timer wake sets the crash marker.
bool begin(bool timerWake, bool crashRestart);

// A power press turned the silent start into a normal boot: from here a crash is an ordinary one.
void normalWake();

// True after a crash in a silent wake, until the next normal wake: no Wi-Fi.
bool blocked();

// Seconds since the last attempt or the last successful sync, whichever is newer; a screen's sync counts too.
// A difference below 0 (the clock was set back since) is ignored. sleepPolicy::NEVER when there is none.
uint32_t secondsSinceAttempt(const timeSource::Snapshot& clock, int64_t rawNow);

bool due(uint32_t secondsSinceAttempt);

// Notes the attempt, right before the radio starts.
void started(int64_t rawNow);
// Ends the silent wake, last before the sleep: clears the crash marker.
void ended();

}  // namespace silentSync

#endif
