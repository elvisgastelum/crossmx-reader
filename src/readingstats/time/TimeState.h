#pragma once

#if CROSSMX_READING_STATS

#include <cstdint>

// The one place the fork reads what is known about the time: later stories (session stamps, stats, screens,
// upload, the clock) ask here and never read halClock, trustedtime or time() themselves.
//
//  - Trusted: the last sync is less than clockPolicy::TRUST_S (6 hours) old, or the clock chip holds a
//    plausible date. A plausible chip date counts even when trustedtime::adopt() vetoed the chip at boot (it read
//    more than a year ahead of the floor): trust here means "a date source exists", not "time() came from the chip".
//  - Drifting: SNTP set the clock this power-on, the clock kept running in sleep, and the last sync is 6 hours old
//    or more. time() is still a date, but it may have drifted.
//  - Estimated: the clock was cut and runs from the saved time, or it was set by hand. Dates from it can be off by
//    the days the device sat powered off or drifted.
//  - Never synced: no floor and no SNTP. time() counts from near 0 and is not a date.
// With the policy off (clockPolicy::keepsClock() false) a sync stays trusted for the whole power-on and Drifting
// never occurs; a manual time over a chip stays Trusted.
// A manual clock setting (manualClock) is a known time too: knownNow is the manual time, not raw time(). Network
// time wins over it while it is trusted: a step voids it.
namespace timeState {

enum class State : uint8_t { Trusted, Drifting, Estimated, NeverSynced };

struct Info {
  State state;
  // Raw time(), not trustedtime::trustedNow(): the floor would hide a step back. 0 while never synced.
  // The manual time instead while `manual`.
  int64_t knownNow;
  bool manual = false;  // knownNow comes from a manual clock setting
};

// What the state depends on, so the rules can be tested without a clock.
struct Inputs {
  bool sntpThisPowerOn;     // timeSource::snapshot().synced
  bool chipPlausible;       // the clock chip holds a date inside the supported window
  bool floorKnown;          // trustedtime::trustedNow() != 0
  int64_t rawNow;           // time()
  bool manualActive;        // a manual clock offset is in effect
  int64_t manualNow;        // the manual UTC now, when manualActive
  int64_t lastSync = 0;     // network time of the latest SNTP step
  bool keepsClock = false;  // clockPolicy::keepsClock()
};

Info classify(const Inputs& in);

// Reads the inputs from the clock, the chip, the floor and the SNTP record, then classifies them.
Info now();

// A plausible date: from 2025-01-01 UTC to 2100-01-01 UTC, the window lib/TrustedTime accepts.
bool plausible(int64_t epoch);

// The clock chip's UTC epoch while it holds a plausible date. False without a chip or with an unset one.
bool chipEpoch(int64_t& out);

// The clock chip's epoch while it counts as a date: plausible, and no chip-board manual record marks it wrong.
bool chipDate(int64_t& out);

// The UTC epoch that counts as the date now: the manual time, else a chip that counts as a date, else the known
// time while Trusted or Estimated. False while never synced. Every "today" and session date reads it.
bool dateEpoch(int64_t& out);

// time() as it is, a date or not: the system clock counts from the restored floor, or from 0 when never synced.
int64_t rawTime();

}  // namespace timeState

#endif
